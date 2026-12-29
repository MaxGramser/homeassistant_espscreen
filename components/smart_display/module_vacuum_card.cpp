// The vacuum card of the module (module vacuum, tier full; docs/MODULES.md, docs/VACUUM.md). A lite screen keeps the
// card it had (render_vacuum_detail) and compiles none of this.
//
// One card that grows with the glass. What matters most comes first, and what the glass has no room for becomes a key
// with words that opens its view of the card; what the robot does not have is not there:
//   1. the robot: its state as a headline and its battery, with its map under it (vacuum_model.h; the add-on cleans the
//      map up and draws it in the screen's look, vacuum_map.py), or the drawn robot of the lite card without one;
//   2. its keys, as Home Assistant's dialog gives them (vacuum_model::first_key), and Locate where it can;
//   3. cleaning per room (vacuum.clean_area): the rooms on the card, picked in the order of the taps with Start
//   counting
//      them, or a key to the rooms view (per floor, pages where they don't all fit, Home Assistant's empty state when
//      no area is linked yet);
//   4. suction and water: the chips of the lite card on the card, or a key in the top bar to their view;
//   5. the robot's routines: a list on the card, or a key to their view.
// Square and standing glass stack it in one column a hand wide; landscape glass puts the map at the left and the rest
// at the right (Start and Dock under both when the right column is too narrow for them side by side); low landscape
// glass puts the state beside the map and one row of keys, each an icon over its word, under it.
//
// The views are the card's own (view): built again when one opens, the back key returns to the card. Picks are the
// card's, painted in place (docs/CARD_PARTS.md); a value of Home Assistant on the card is bound or in its shape.
// Compiled on its own, as media_library.cpp and page_receiver.cpp are: every header of this component lands in
// main.cpp, and on Xtensa the literal pool of one object file must stay within reach of all of its code (an S3 build of
// the Guition failed to link with this card inline). runtime_tiles.h knows it by its header.
#define SD_GLOBALS_ELSEWHERE  // the globals of the headers are main.cpp's (sd_global.h)
#include "esphome/core/defines.h"
#ifdef SD_MOD_VACUUM_CARD
#include "esphome/core/log.h"
#include "module_vacuum_floor.h"
#include "runtime_tiles.h"

namespace runtime_tiles {
namespace vacuum_card {
using vacuum_model::Data;
using vacuum_model::Key;

// ---- The card's own state: which view, what is picked, and the map it asks for ----
enum View : uint8_t { MAIN, ROOMS, ROUTINES, HOW, NOTICES };
inline View view = MAIN;
inline std::string entity;          // the robot the state belongs to
inline std::vector<uint8_t> picks;  // rooms in the order of the taps (indexes into Data::rooms)
inline int floor = 0, page = 0;     // the rooms view's floor and page
struct MapAsk {
  std::string entity, map, mark;
  int w = 0, h = 0;
  uint32_t ground = 0;
  bool dark = false;
  bool valid() const { return !entity.empty() && !map.empty() && !mark.empty() && w > 0 && h > 0; }
};

inline MapAsk map_ask;
inline std::string map_shown;  // the key of the picture on the card now; it stays until the next one is here
inline lv_obj_t *map_picture = nullptr;
// The robot over its map, where it says it is (module_vacuum_floor.h), in the map's place.
inline lv_obj_t *map_robot_canvas = nullptr;
inline vacuum_floor::Scene *map_robot_scene = nullptr;
// The firmware's one spinner in the map's place until the map is here; it goes too when the app has none to give.
inline lv_obj_t *map_spinner = nullptr;
inline std::string map_missing;  // the key the app had no picture for
// The card's keys by name, for the renders (tools/render/host.py, render_vacuum) and a diagnosis.
struct Hit {
  const char *name;
  lv_obj_t *obj;
};

inline std::vector<Hit> hits;
inline lv_obj_t *named(const char *name, lv_obj_t *key) {
  hits.push_back({name, key});
  return key;
}

// A view of the card, not a command: it opens while the last one is on its way.
inline Does shows_part(CardTap tap, int arg = 0) { return {tap, arg, When::VIEW}; }

constexpr const char *ICON_ROOMS = "\U000F0FE6", *ICON_ROUTINES = "\U000F0411", *ICON_HOW = "\U000F0210",
                     *ICON_LOCATE = "\U000F034E", *ICON_PLAY = "\U000F040A", *ICON_PAUSE = "\U000F03E4",
                     *ICON_STOP = "\U000F04DB", *ICON_DOCK = "\U000F05F8", *ICON_CHEVRON = "\U000F0142",
                     *ICON_BACK = "\U000F0141", *ICON_ROBOT = "\U000F070D";

inline const Data *data_of(const Tile &t) { return t.extra().vacuum.get(); }
inline vacuum_model::Can can_of(const Tile &t) { return vacuum_model::can(t.supported); }
inline bool by_room(const Tile &t) {
  const Data *d = data_of(t);
  return d && can_of(t).by_area && d->by_room();
}

inline bool has_routines(const Tile &t) {
  const Data *d = data_of(t);
  return d && !d->routines.empty();
}

inline bool shows_map(const Tile &t) {
  const Data *d = data_of(t);
  return d && d->has_map() && camera_supported();
}

inline bool has_how(const Tile &t) { return t.choice('m') || t.choice('s') || t.choice('w'); }
// The card the screen had opened last for another robot is forgotten.
inline void follow(const Tile &t) {
  if (t.entity == entity) return;
  entity = t.entity;
  view = MAIN;
  picks.clear();
  floor = page = 0;
}

inline void reset() {
  view = MAIN;
  picks.clear();
  floor = page = 0;
  map_ask = MapAsk{};
}

// ---- Sizes, from the look ----
struct Metrics {
  bool large;
  int pad, gap, in, action_h, key_h, chip_h, row_h, radius;
  const lv_font_t *big, *text, *small, *icons, *small_icons;
};

inline Metrics metrics() {
  const bool large = ui::large();
  Metrics m{};
  m.large = large;
  m.pad = overlay_card::pad();
  m.gap = ui::px(large ? 12 : 6);
  m.in = ui::px(large ? 16 : 10);
  m.action_h = kit::main_key();
  m.key_h = kit::main_key();
  m.chip_h = kit::chip();
  m.row_h = kit::row_key();
  m.radius = lv_obj_get_style_radius(widgets[0].tile, LV_PART_MAIN);
  m.big = watch_font ? watch_font : detail_font;
  m.text = large ? detail_font : (control_font ? control_font : detail_font);
  m.small = small_font ? small_font : detail_font;
  m.icons = mini_icon_font ? mini_icon_font : detail_font;
  m.small_icons = watch_icon_font ? watch_icon_font : m.icons;
  return m;
}

inline int line_of(const lv_font_t *f) { return static_cast<int>(lv_font_get_line_height(f)); }
// The glyph of an area's icon when the font carries it, else Home Assistant's own icon for an area.
inline std::string room_glyph(uint32_t icon, const lv_font_t *font) {
  if (icon && font) {
    lv_font_glyph_dsc_t dsc;
    if (lv_font_get_glyph_dsc(font, &dsc, icon, 0)) return tile_icon::utf8(icon);
  }
  return ICON_ROOMS;
}

// ---- What its keys show: another view, another floor of the rooms ----
inline void open_view(View v) {
  view = v;
  page = 0;
  show_card_again();
}

inline void view_tap(Tile &, int v) { open_view(static_cast<View>(v)); }
inline void floor_tap(Tile &, int i) {
  if (i == floor) return;
  floor = i;
  page = 0;
  show_card_again();
}

// ---- Parts ----
// A card's row that a finger picks, or a tile of one: paper with a card's hairline.
inline constexpr kit::Tone PAPER_ROW{theme::CARD,      theme::CARD_PRESSED, theme::INK,
                                     kit::Tone::NEVER, LV_OPA_COVER,        theme::LINE};
inline lv_obj_t *glyph(lv_obj_t *parent, const std::string &g, int x, int y, const lv_font_t *font, uint32_t color) {
  return kit::icon(parent, g, {.x = x, .y = y, .font = font, .ink = color});
}

inline void glyph_centred(lv_obj_t *parent, const std::string &g, int x, int y, int w, int h, const lv_font_t *font,
                          uint32_t color) {
  glyph(parent, g, x + (w - text_width(g, font)) / 2, y + (h - line_of(font)) / 2, font, color);
}

// The robot's header: the state as a headline (vacuum_badge_text: the wait and a slow answer too), the battery at its
// right, or under it in a narrow header; while it cleans a line with the room and how far, and a thin bar; on an error
// why, in red.
inline bool cleaning(const Tile &t) { return t.state == "cleaning"; }
// The headline: why it stopped when the robot's integration says so (the reason is the news), else the state as the
// lite card words it (vacuum_badge_text: the wait and a slow answer too).
// The headline: the state as the lite card words it (vacuum_badge_text: the wait and a slow answer too); on an error
// with a reason Home Assistant's word for it, the reason on the line under it, so a long reason is never cut.
inline bool has_reason(const Tile &t) {
  const Data *d = data_of(t);
  return t.state == "error" && d && !d->error.empty();
}

inline std::string headline(const Tile &t) {
  if (has_reason(t) && !t.loading(esphome::millis())) return tr(txt::ha_vacuum_error);
  return vacuum_badge_text(t);
}

inline void headline_paint(lv_obj_t *o, const Tile &t, const CardPart &) { label(o, headline(t)); }
inline std::string detail_line(const Tile &t, int room, const lv_font_t *font) {
  const Data *d = data_of(t);
  if (t.available() && t.extra().notice_said(t.state)) return vacuum_notices::words(t);
  if (has_reason(t)) return d->error;
  if (!cleaning(t)) return "";
  std::string parts[3] = {
      t.extra().room, d && d->progress >= 0 ? screen_text::percent(d->progress) : "",
      d && std::isfinite(d->area) ? screen_text::with_unit(screen_text::decimal(d->area, 0), "m²") : ""};
  for (int n = 3; n > 0; --n) {
    std::string out;
    for (int i = 0; i < n; ++i)
      if (!parts[i].empty()) out += (out.empty() ? "" : "  ·  ") + parts[i];
    if (text_width(out, font) <= room || n == 1) return out;
  }
  return "";
}

inline bool has_line(const Tile &t) { return !detail_line(t, 100000, detail_font).empty(); }
inline bool has_bar(const Tile &t) {
  const Data *d = data_of(t);
  return cleaning(t) && d && d->progress >= 0;
}

inline bool has_battery(const Tile &t) { return std::isfinite(t.battery); }
inline int header_h(const Tile &t, const Metrics &m, bool stacked) {
  return line_of(m.big) + (stacked && has_battery(t) ? ui::px(4) + line_of(m.text) : 0) +
         (has_line(t) ? ui::px(4) + line_of(m.text) : 0) + (has_bar(t) ? ui::px(12) : 0);
}

// The header as wide as its longest words need: the state, the battery and the card's padding.
inline int header_need(const Tile &t, const Metrics &m) {
  const int battery = has_battery(t) ? vacuum_power(nullptr, t, 0, 0, m.text, m.large) : 0;
  int words = text_width(headline(t), m.big);
  for (auto id : {txt::ha_vacuum_cleaning, txt::ha_vacuum_returning, txt::ha_vacuum_docked})
    words = std::max(words, text_width(tr(id), m.big));
  return 2 * m.in + ui::px(20) + words + ui::px(12) + battery;
}

inline void line_paint(lv_obj_t *o, const Tile &t, const CardPart &part) {
  label(o, detail_line(t, static_cast<int>(part.arg), lv_obj_get_style_text_font(o, LV_PART_MAIN)));
}

inline void bar_paint(lv_obj_t *o, const Tile &t, const CardPart &part) {
  const Data *d = data_of(t);
  set_number(o, LV_STYLE_WIDTH,
             std::max<int>(ui::px(4), static_cast<int>(part.arg) * (d ? std::max(0, d->progress) : 0) / 100));
}

inline void header(lv_obj_t *parent, const Tile &t, int x, int y, int w, const Metrics &m, bool stacked) {
  const VacuumLook look = vacuum_look(t.state);
  const int dot = ui::px(m.large ? 10 : 8),
            battery = has_battery(t) ? vacuum_power(nullptr, t, 0, 0, m.text, m.large) : 0;
  // The state's colour, as Home Assistant colours a vacuum: red on an error, grey while it is not there.
  const uint32_t colour = theme::mark(t.state == "error" ? theme::foreground(theme::ha::RED)
                                      : !t.available()   ? theme::hex(theme::OFF)
                                                         : look.accent);
  kit::box(parent, {{x, y + (line_of(m.big) - dot) / 2, dot, dot}, colour, dot / 2});
  const int tx = x + dot + ui::px(10), tw = x + w - tx;
  vacuum_badge =
      card_bind(kit::words(parent, headline(t),
                           {.x = tx, .y = y, .w = stacked || !battery ? tw : tw - battery - ui::px(12), .font = m.big}),
                t, headline_paint);
  int ly = y + line_of(m.big);
  if (battery) {
    if (stacked) {
      ly += ui::px(4);
      vacuum_power(parent, t, tx, ly, m.text, m.large);
      ly += line_of(m.text);
    } else vacuum_power(parent, t, x + w - battery, y + (line_of(m.big) - line_of(m.text)) / 2, m.text, m.large);
  }
  if (has_line(t)) {
    ly += ui::px(4);
    card_bind(
        kit::words(parent, "",
                   {.x = tx,
                    .y = ly,
                    .w = tw,
                    .font = m.text,
                    .ink = t.extra().notice_said(t.state) ? kit::Colour(vacuum_notices::ink(t.extra().notice()->level))
                                                          : kit::Colour(theme::MUTED)}),
        t, line_paint, "", tw);
    ly += line_of(m.text);
  }
  if (has_bar(t)) {
    ly += ui::px(8);
    const int bar = ui::px(4);
    kit::box(parent, {{tx, ly, tw, bar}, theme::TRACK, bar / 2});
    card_bind(kit::box(parent, {{tx, ly, bar, bar}, theme::foreground(theme::ha::TEAL), bar / 2}), t, bar_paint, "",
              tw);
  }
}

// The map's picture: what the store has for the card's key, else the one it showed until the next is here.
inline std::string map_look(const MapAsk &a) {
  char tail[48];
  snprintf(tail, sizeof(tail), "|%dx%d|%06X|%d", a.w, a.h, (unsigned) a.ground, a.dark ? 1 : 0);
  return a.entity + tail;
}

inline std::string map_key(const MapAsk &a) { return "vmap|" + a.mark + "|" + map_look(a); }
// With the map on the glass, the robot on it; before that there is nothing for it to stand on.
inline void map_robot_paint(lv_obj_t *o, const Tile &t, const CardPart &) {
  const Data *d = data_of(t);
  const bool shown =
      map_picture && !lv_obj_has_flag(map_picture, LV_OBJ_FLAG_HIDDEN) &&
      vacuum_floor::map(map_robot_scene, o,
                        {t.entity, t.state, d ? d->progress : -1, vacuum_live::starting(t.state), d && d->own_map()},
                        true);
  set_hidden(o, !shown);
}

inline void draw_map_robot(lv_event_t *e) { vacuum_floor::paint(map_robot_scene, e); }
inline void map_paint(lv_obj_t *o, const Tile &t, const CardPart &part) {
#if LV_USE_IMAGE
  if (!map_ask.valid()) return;
  const std::string key = map_key(map_ask);
  auto *src = picture_of(key);
  // Until the robot's next map is here the card keeps the one it shows, of the same size and look only: after a change
  // of look or size the old one would be the wrong picture (a dark map on a light card).
  const std::string look = "|" + map_look(map_ask);
  const bool same_look =
      map_shown.size() > look.size() && map_shown.compare(map_shown.size() - look.size(), look.size(), look) == 0;
  if (!src && same_look) src = picture_of(map_shown);
  else if (src && map_shown != key) {
    if (!map_shown.empty()) picture_retire(map_shown);
    map_shown = key;
  }
  if (src && lv_image_get_src(o) != src) {
    lv_image_set_src(o, src);
    lv_obj_invalidate(o);
  }
  set_hidden(o, !src);
  if (map_spinner) set_hidden(map_spinner, src || map_missing == key);
  if (map_robot_canvas) map_robot_paint(map_robot_canvas, t, part);
#else
  (void) o;
  (void) t;
  (void) part;
#endif
}

// The drawn robot of the lite card, for a robot without a map or a board without pictures.
inline void robot_drawing(lv_obj_t *parent, const Tile &t, int x, int y, int size) {
  vacuum_robot(parent, x, y, size, vacuum_look(t.state));
}

// The hero card: the header over the map (beside it on low glass), or the drawn robot beside the header.
inline int robot_size(const Metrics &m) { return ui::px(m.large ? 84 : 56); }
inline int map_aspect_h(int w) { return w * 10 / 22; }  // until the map's own shape is known, a robot's map is wide
inline int hero_natural(const Tile &t, const Metrics &m, int w) {
  if (!shows_map(t)) return 2 * m.in + std::max(robot_size(m), header_h(t, m, true));
  // Worked out for the robot at rest: the lines that come while it cleans take their room from the map.
  return 2 * m.in + line_of(m.big) + ui::px(12) + map_aspect_h(w - 2 * m.in);
}

inline int hero_least(const Tile &t, const Metrics &m) {
  if (!shows_map(t)) return 2 * m.in + std::max(ui::px(48), header_h(t, m, true));
  return 2 * m.in + line_of(m.big) + ui::px(12) + ui::mm(16);
}

inline void hero(const Tile &t, int x, int y, int w, int h, const Metrics &m, bool side) {
  auto *card = detail_card(x, y, w, h);
  const int iw = w - 2 * m.in, ih = h - 2 * m.in;
  if (!shows_map(t)) {
    const int d = std::min(robot_size(m), ih);
    robot_drawing(card, t, m.in, m.in + (ih - d) / 2, d);
    const int hx = m.in + d + ui::px(16), hh = header_h(t, m, true);
    header(card, t, hx, m.in + (ih - hh) / 2, w - hx - m.in, m, true);
    return;
  }
  int mx = m.in, my, mw = iw, mh;
  if (side) {  // low glass: the header at the left, the map beside it
    const int hw = std::min(iw * 11 / 20, std::max(header_need(t, m) - 2 * m.in,
                                                   ui::px(26) + text_width(detail_line(t, iw, m.text), m.text)));
    const int hh = header_h(t, m, true);
    header(card, t, m.in, m.in + (ih - hh) / 2, hw, m, true);
    mx = m.in + hw + ui::px(12);
    mw = iw - hw - ui::px(12);
    my = m.in;
    mh = ih;
  } else {
    header(card, t, m.in, m.in, iw, m, false);
    my = m.in + header_h(t, m, false) + ui::px(12);
    mh = h - my - m.in;
  }
  if (mw < 16 || mh < 16) return;
  const Data *d = data_of(t);
  map_ask = MapAsk{t.entity, d->map_entity, d->map_mark, mw, mh, theme::hex(theme::CARD), theme::dark};
#if LV_USE_IMAGE
  const int size = ui::px(m.large ? 40 : 28);
  map_spinner = spinner_create(card, size, ui::px(m.large ? 4 : 3));
  if (map_spinner) lv_obj_set_pos(map_spinner, mx + (mw - size) / 2, my + (mh - size) / 2);
  map_picture = lv_image_create(card);
  lv_obj_remove_flag(map_picture, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_pos(map_picture, mx, my);
  lv_obj_add_flag(map_picture, LV_OBJ_FLAG_HIDDEN);
  card_bind(map_picture, t, map_paint);
  map_robot_canvas = kit::room(card, {mx, my, mw, mh});
  lv_obj_add_flag(map_robot_canvas, LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_event_cb(map_robot_canvas, draw_map_robot, LV_EVENT_DRAW_MAIN, nullptr);
  lv_obj_add_event_cb(
      map_robot_canvas,
      [](lv_event_t *) {
        vacuum_floor::release(map_robot_scene);
        map_robot_canvas = nullptr;
      },
      LV_EVENT_DELETE, nullptr);
  card_bind(map_robot_canvas, t, map_robot_paint);
#endif
}

// The keys under the robot: the first in blue, the second beside it, Locate as a round key at the end when there is
// room (Home Assistant keeps it with the commands).
struct KeyLook {
  const char *icon;
  std::string words;
};

inline KeyLook look_of(Key k) {
  switch (k) {
    case Key::START: return {ICON_PLAY, tr(txt::vacuum_clean)};
    case Key::RESUME: return {ICON_PLAY, tr(txt::vacuum_resume)};
    case Key::PAUSE: return {ICON_PAUSE, tr(txt::vacuum_pause)};
    case Key::STOP: return {ICON_STOP, tr(txt::vacuum_stop)};
    case Key::DOCK: return {ICON_DOCK, tr(txt::vacuum_dock)};
    default: return {"", ""};
  }
}

inline std::string start_words(const Tile &t, bool counted) {
  const Key k = vacuum_model::first_key(t.state, can_of(t));
  if (k == Key::START && counted && !picks.empty())
    return tr(txt::vacuum_clean) + std::string(" (") + std::to_string(picks.size()) + ")";
  return look_of(k).words;
}

inline int key_need(const std::string &words, const Metrics &m) {
  return text_width(ICON_PLAY, m.icons) + ui::px(8) + text_width(words, m.text) + 2 * ui::px(14);
}

inline int keys_side_need(const Tile &t, const Metrics &m, bool counted) {
  const Key second = vacuum_model::second_key(t.state, can_of(t));
  return key_need(start_words(t, counted), m) + (second != Key::NONE ? m.gap + key_need(look_of(second).words, m) : 0);
}

inline bool locate_in_row(const Tile &t, int w, const Metrics &m, bool counted) {
  return can_of(t).locate && w >= keys_side_need(t, m, counted) + m.gap + m.action_h;
}

inline int keys_least(const Tile &t, const Metrics &m, bool counted) {
  return key_need(start_words(t, counted), m) +
         (vacuum_model::second_key(t.state, can_of(t)) != Key::NONE ? m.gap + m.action_h : 0);
}

// The first key's words follow the picks ("Clean (2)").
inline void start_paint(lv_obj_t *o, const Tile &t, const CardPart &part) {
  kit::say(o, start_words(t, part.arg != 0));
}

// What the card's keys do.
inline void clean_picked(Tile &t, int) {
  // The rooms picked, in the order of the taps (Home Assistant's clean_area).
  const Data *d = data_of(t);
  const std::string areas = d && !picks.empty() && can_of(t).by_area ? vacuum_model::areas_template(*d, picks) : "";
  if (areas.empty()) return;
  command(t, "vacuum.clean_area", "cleaning_area_id", areas);
  picks.clear();
  if (view == ROOMS) view = MAIN;
  show_card_again();
}

inline void first_tap(Tile &t, int) {
  const Key k = vacuum_model::first_key(t.state, can_of(t));
  if (k == Key::START && data_of(t) && !picks.empty() && can_of(t).by_area) clean_picked(t, 0);
  else if (k != Key::NONE) command(t, vacuum_model::service(k));
}

inline void second_tap(Tile &t, int) {
  const Key k = vacuum_model::second_key(t.state, can_of(t));
  if (k != Key::NONE) command(t, vacuum_model::service(k));
}

inline void keys(const Tile &t, int x, int y, int w, const Metrics &m, bool counted) {
  const Key first = vacuum_model::first_key(t.state, can_of(t)), second = vacuum_model::second_key(t.state, can_of(t));
  if (locate_in_row(t, w, m, counted)) {
    named("locate", card_key({.at = {x + w - m.action_h, y, m.action_h, m.action_h},
                              .icon = ICON_LOCATE,
                              .font = m.icons,
                              .tone = {theme::TRACK, theme::KEY_PRESSED, theme::SLATE}},
                             {vacuum_tap, VACUUM_LOCATE}));
    w -= m.action_h + m.gap;
  }
  if (first == Key::NONE) return;
  auto first_key = [&](int fw) {
    const std::string words = start_words(t, counted);
    auto *k = card_key({.at = {x, y, fw, m.action_h},
                        .icon = look_of(first).icon,
                        .words = words.c_str(),
                        .font = m.text,
                        .icon_font = m.icons,
                        .tone = kit::ACCENT},
                       {first_tap});
    named("first", card_bind(k, t, start_paint, "", counted));
  };
  if (second == Key::NONE) {
    first_key(w);
    return;
  }
  const KeyLook b = look_of(second);
  int fw = std::max((w - m.gap) * 3 / 5, key_need(start_words(t, counted), m));
  if (w - fw - m.gap < key_need(b.words, m))
    fw = std::max(key_need(start_words(t, counted), m), w - m.gap - key_need(b.words, m));
  if (w - fw - m.gap < key_need(b.words, m)) fw = w - m.gap - m.action_h;  // its icon alone
  first_key(fw);
  named("second", card_key({.at = {x + fw + m.gap, y, w - fw - m.gap, m.action_h},
                            .icon = b.icon,
                            .words = b.words.c_str(),
                            .font = m.text,
                            .icon_font = m.icons,
                            .tone = kit::LINED},
                           {second_tap}));
}

// A key that opens a view, as the effects row looks: the icon, the words, a chevron.
inline int page_key_need(const std::string &words, const Metrics &m) {
  return 2 * ui::px(16) + line_of(m.icons) + ui::px(12) + text_width(words, m.text) + ui::px(10) +
         text_width(ICON_CHEVRON, m.icons);
}

struct ViewKey {
  View view;
  const char *name, *icon;
  uint16_t words;
};

constexpr ViewKey ROOMS_KEY{ROOMS, "rooms", ICON_ROOMS, txt::vacuum_by_room},
    ROUTINES_KEY{ROUTINES, "routines", ICON_ROUTINES, txt::vacuum_routines};
inline int page_key_need(const ViewKey &key, const Metrics &m) { return page_key_need(tr(key.words), m); }
inline void page_key(const ViewKey &key, int x, int y, int w, int h, const Metrics &m) {
  auto *k = named(key.name, card_row(detail_root, {.at = {x, y, w, h}, .tone = PAPER_ROW, .radius = m.radius},
                                     shows_part(view_tap, key.view)));
  const int e = ui::px(16), iw = line_of(m.icons), cw = text_width(ICON_CHEVRON, m.icons);
  glyph(k, key.icon, e, (h - iw) / 2, m.icons, theme::hex(theme::ROW_ICON));
  kit::words(k, tr(key.words),
             {.x = e + iw + ui::px(12),
              .y = (h - line_of(m.text)) / 2,
              .w = w - 2 * e - iw - ui::px(12) - cw - ui::px(10),
              .font = m.text});
  glyph(k, ICON_CHEVRON, w - e - cw, (h - iw) / 2, m.icons, theme::hex(theme::CHEVRON));
}

// Suction and water: the lite card's rows (mode, suction, water), the ones the chosen mode uses.
struct HowRows {
  const Choice *mode, *suction, *water;
  bool automatic;
};

inline HowRows how_rows(const Tile &t) {
  const uint32_t now = esphome::millis();
  const auto rows = tile_controls::vacuum_rows(t, now);
  const Choice *mode = t.choice('m');
  return {mode, rows.suction ? t.choice('s') : nullptr, rows.water ? t.choice('w') : nullptr,
          mode && tile_controls::vacuum_role(t, now) == 'a'};
}

inline int level_h(const Metrics &m) { return std::max(ui::touch_min() * 3 / 4, ui::px(m.large ? 44 : 32)); }
inline int how_h(const Tile &t, const Metrics &m) {
  const HowRows r = how_rows(t);
  const int step = ui::px(m.large ? 10 : 6);
  int h = 2 * ui::px(m.large ? 14 : 8), n = 0;
  if (r.mode) {
    h += m.chip_h;
    ++n;
  }
  if (r.suction) {
    h += level_h(m);
    ++n;
  }
  if (r.water) {
    h += level_h(m);
    ++n;
  }
  if (r.automatic) {
    h += line_of(m.text);
    ++n;
  }
  return h + std::max(0, n - 1) * step;
}

inline int segments_need(const Choice *c, const Metrics &m) {
  if (!c) return 0;
  int w = 0;
  for (const auto &l : c->labels) w += text_width(l, small_font ? small_font : m.text) + ui::px(14);
  return w;
}

inline int how_need(const Tile &t, const Metrics &m) {
  const HowRows r = how_rows(t);
  const int icon_w = ui::px(m.large ? 40 : 26);
  return 2 * ui::px(m.large ? 14 : 8) +
         std::max({segments_need(r.mode, m), r.suction ? icon_w + segments_need(r.suction, m) : 0,
                   r.water ? icon_w + segments_need(r.water, m) : 0});
}

inline void how(const Tile &t, int x, int y, int w, const Metrics &m) {
  const HowRows r = how_rows(t);
  detail_card(x, y, w, how_h(t, m));
  const int e = ui::px(m.large ? 14 : 8), step = ui::px(m.large ? 10 : 6), icon_w = ui::px(m.large ? 40 : 26),
            lh = level_h(m);
  int cx = x + e, cw = w - 2 * e, cy = y + e;
  if (r.mode) {
    vacuum_segments(t, *r.mode, {cx, cy, cw, m.chip_h}, m.text);
    cy += m.chip_h + step;
  }
  auto level = [&](const Choice &row, const char *icon) {
    kit::words(detail_root, icon,
               {.x = cx, .y = cy + (lh - line_of(m.icons)) / 2, .w = icon_w, .font = m.icons, .ink = theme::SUBTLE});
    vacuum_segments(t, row, {cx + icon_w, cy, cw - icon_w, lh}, m.text);
    cy += lh + step;
  };
  if (r.suction) level(*r.suction, "\U000F0210");
  if (r.water) level(*r.water, "\U000F058C");
  if (r.automatic) {
    const bool smart = tile_controls::shown_value(t, *r.mode, esphome::millis()).find("smart") != std::string::npos;
    kit::words(detail_root, tr(smart ? txt::vacuum_robot_chooses : txt::vacuum_per_room),
               {.x = cx, .y = cy, .w = cw, .font = m.text, .ink = theme::SUBTLE, .align = LV_TEXT_ALIGN_CENTER});
  }
}

// Room chips: the room's icon and name; a picked one is blue, with its place in the order where the icon was.
inline int chip_cols(const Data &d, int w, const Metrics &m) {
  int widest = 0;
  for (const auto &r : d.rooms) widest = std::max(widest, text_width(r.name, m.text));
  const int need = widest + line_of(m.icons) + ui::px(8) + 2 * ui::px(14);
  for (int c = static_cast<int>(d.rooms.size()); c > 1; --c)
    if (c != 3 && (w - (c - 1) * ui::px(8)) / c >= need) return c;
  return 1;
}

inline int chips_rows(const Data &d, int w, const Metrics &m) {
  const int c = chip_cols(d, w, m);
  return (static_cast<int>(d.rooms.size()) + c - 1) / c;
}

inline int chips_h(const Data &d, int w, const Metrics &m) {
  const int r = chips_rows(d, w, m);
  return r * m.chip_h + (r - 1) * ui::px(8);
}

// A room tapped, on its chip or its tile: picked, or put back.
inline void pick_tap(Tile &t, int room) {
  const Data *d = data_of(t);
  if (!d || room >= static_cast<int>(d->rooms.size())) return;
  vacuum_model::toggle(picks, static_cast<uint8_t>(room));
  redraw_detail();
}

// A chip's parts, painted from the picks: the chip, its icon, its number's disc and number, its name.
inline void chip_paint(lv_obj_t *o, const Tile &, const CardPart &part) {
  const int at = vacuum_model::place(picks, static_cast<uint8_t>(part.arg));
  set_color(o, LV_STYLE_BG_COLOR, theme::color(at ? theme::ACCENT : theme::TRACK));
  if (auto *icon = lv_obj_get_child(o, 0)) set_hidden(icon, at != 0);
  if (auto *disc = lv_obj_get_child(o, 1)) {
    set_hidden(disc, at == 0);
    if (auto *n = lv_obj_get_child(disc, 0)) label(n, at ? std::to_string(at) : "");
  }
  if (auto *name = lv_obj_get_child(o, 2))
    set_color(name, LV_STYLE_TEXT_COLOR, theme::color(at ? theme::ON_ACCENT : theme::INK));
}

inline void chips(const Tile &t, const Data &d, int x, int y, int w, const Metrics &m) {
  const int c = chip_cols(d, w, m), g = ui::px(8), cw = (w - (c - 1) * g) / c;
  for (size_t i = 0; i < d.rooms.size(); ++i) {
    const int cx = x + static_cast<int>(i % c) * (cw + g), cy = y + static_cast<int>(i / c) * (m.chip_h + g);
    auto *o =
        named("room", card_key({.at = {cx, cy, cw, m.chip_h}, .tone = {theme::TRACK, theme::ACCENT_TINT, theme::INK}},
                               shows_part(pick_tap, static_cast<int>(i))));
    const int iw = line_of(m.icons), ix = ui::px(14);
    glyph(o, room_glyph(d.rooms[i].icon, m.icons), ix, (m.chip_h - iw) / 2, m.icons, theme::hex(theme::MUTED));
    auto *disc = kit::box(o, {{ix, (m.chip_h - iw) / 2, iw, iw}, theme::ON_ACCENT, iw / 2});
    kit::words(disc, "",
               {.y = (iw - line_of(m.small)) / 2,
                .w = iw,
                .font = m.small,
                .ink = theme::ACCENT,
                .align = LV_TEXT_ALIGN_CENTER});
    kit::words(o, d.rooms[i].name,
               {.x = ix + iw + ui::px(8),
                .y = (m.chip_h - line_of(m.text)) / 2,
                .w = cw - ix - iw - ui::px(8) - ui::px(10),
                .font = m.text});
    card_bind(o, t, chip_paint, "", static_cast<intptr_t>(i));
  }
}

inline void routine_tap(Tile &t, int i) {
  if (const Data *d = data_of(t); d && i < static_cast<int>(d->routines.size()))
    action("button.press", d->routines[i].entity);
}

// The routines as rows: a play disc and the name; a tap runs one. `first` and `count` draw a part of them (a page of
// the routines view), in `cols` columns.
inline int routines_h(int count, const Metrics &m, int cols = 1) {
  const int rows = (count + cols - 1) / std::max(1, cols);
  return rows * (m.row_h + ui::px(8)) - ui::px(8);
}

inline int routines_h(const Data &d, const Metrics &m) { return routines_h(static_cast<int>(d.routines.size()), m); }
inline void routines(const Data &d, int x, int y, int w, const Metrics &m, size_t first = 0, size_t count = SIZE_MAX,
                     int cols = 1) {
  const size_t end = std::min(d.routines.size(), count == SIZE_MAX ? d.routines.size() : first + count);
  const int g = ui::px(8), cw = (w - (cols - 1) * m.gap) / std::max(1, cols);
  for (size_t i = first; i < end; ++i) {
    const int slot = static_cast<int>(i - first), rx = x + (slot % cols) * (cw + m.gap),
              ry = y + (slot / cols) * (m.row_h + g);
    auto *k =
        named("routine", card_row(detail_root, {.at = {rx, ry, cw, m.row_h}, .tone = PAPER_ROW, .radius = m.radius},
                                  {routine_tap, static_cast<int>(i)}));
    const int disc = ui::px(m.large ? 36 : 28), e = ui::px(12);
    auto *circle = kit::box(k, {{e, (m.row_h - disc) / 2, disc, disc}, theme::field(theme::ha::TEAL, 36), disc / 2});
    glyph_centred(circle, ICON_PLAY, 0, 0, disc, disc, m.small_icons, theme::foreground(theme::ha::TEAL));
    kit::words(k, d.routines[i].name,
               {.x = e + disc + ui::px(12),
                .y = (m.row_h - line_of(m.text)) / 2,
                .w = cw - 2 * e - disc - ui::px(12),
                .font = m.text});
  }
}

// A round key either side, and the page bar's dots between them.
inline void page_tap(Tile &, int by) {
  page = std::max(0, page + by);
  show_card_again();
}

inline void pager_key(int x, int y, int k, bool forward, bool off, const Metrics &m) {
  named(forward ? "page on" : "page back", card_key({.at = {x, y, k, k},
                                                     .icon = forward ? ICON_CHEVRON : ICON_BACK,
                                                     .font = m.icons,
                                                     .tone = {theme::TRACK, theme::KEY_PRESSED, theme::INK},
                                                     .enabled = !off},
                                                    shows_part(page_tap, forward ? 1 : -1)));
}

inline void pager(int x, int y, int w, int k, int page_now, int pages, const Metrics &m) {
  pager_key(x, y, k, false, page_now == 0, m);
  pager_key(x + w - k, y, k, true, page_now >= pages - 1, m);
  page_bar::dots(kit::room(detail_root, {x + k, y, w - 2 * k, k}), page_now, pages);
}

inline int heading_h(const Metrics &m) { return line_of(m.small) + ui::px(8); }
inline void heading(int x, int y, int w, const std::string &words, const Metrics &m) {
  kit::words(detail_root, words,
             {.x = x + ui::px(4), .y = y, .w = w - ui::px(8), .font = m.small, .ink = theme::MUTED});
}

// ---- The plan: the blocks under the hero, in order of importance, each on the card or as a key ----
struct Block {
  int h;
  int min_w;
  std::function<void(int x, int y, int w)> draw;
};

struct Plan {
  bool rooms, how, routines;
};

inline std::vector<Block> blocks(const Tile &t, const Metrics &m, const Plan &p, int w, bool with_keys) {
  std::vector<Block> out;
  const Data *d = data_of(t);
  const Tile *tp = &t;
  const Metrics mm = m;
  if (with_keys)
    out.push_back({m.action_h, keys_least(t, m, p.rooms),
                   [tp, mm, p](int x, int y, int bw) { keys(*tp, x, y, bw, mm, p.rooms); }});
  if (p.rooms && d) {
    // On the card only while every room fits in two rows of chips; else the view has them.
    const bool fits = chips_rows(*d, w, m) <= 2 && d->floors.size() < 2 && !d->rooms.empty();
    out.push_back({fits ? heading_h(m) + chips_h(*d, w, m) : 1 << 20, 0, [tp, d, mm](int x, int y, int bw) {
                     heading(x, y, bw, tr(txt::vacuum_by_room), mm);
                     chips(*tp, *d, x, y + heading_h(mm), bw, mm);
                   }});
  }
  if (p.how) out.push_back({how_h(t, m), how_need(t, m), [tp, mm](int x, int y, int bw) { how(*tp, x, y, bw, mm); }});
  if (p.routines && d)
    out.push_back({heading_h(m) + routines_h(*d, m), 0, [d, mm](int x, int y, int bw) {
                     heading(x, y, bw, tr(txt::vacuum_routines), mm);
                     routines(*d, x, y + heading_h(mm), bw, mm);
                   }});
  // The keys to the views of what is not on the card: side by side when both fit, else one above the other.
  std::vector<ViewKey> views;
  if (by_room(t) && !p.rooms) views.push_back(ROOMS_KEY);
  if (has_routines(t) && !p.routines) views.push_back(ROUTINES_KEY);
  int need = 0;
  for (const auto &key : views) need = std::max(need, page_key_need(key, m));
  if (views.size() == 2 && w >= 2 * need + m.gap) {
    out.push_back({m.key_h, need, [mm](int x, int y, int bw) {
                     const int kw = (bw - mm.gap) / 2;
                     page_key(ROOMS_KEY, x, y, kw, mm.key_h, mm);
                     page_key(ROUTINES_KEY, x + kw + mm.gap, y, kw, mm.key_h, mm);
                   }});
  } else {
    for (const auto &key : views)
      out.push_back({m.key_h, need, [key, mm](int x, int y, int bw) { page_key(key, x, y, bw, mm.key_h, mm); }});
  }
  return out;
}

inline int stack_h(const std::vector<Block> &v, int gap) {
  int h = 0;
  for (auto &b : v) h += b.h + gap;
  return v.empty() ? 0 : h - gap;
}

inline bool fits_w(const std::vector<Block> &v, int w) {
  for (auto &b : v)
    if (b.min_w > w) return false;
  return true;
}

// From the richest plan to the plainest, only with what the robot has.
inline std::vector<Plan> plans(const Tile &t) {
  static const Plan all[] = {{1, 1, 1}, {1, 1, 0}, {1, 0, 1}, {1, 0, 0}, {0, 1, 1}, {0, 1, 0}, {0, 0, 1}, {0, 0, 0}};
  std::vector<Plan> out;
  for (Plan p : all) {
    p.rooms = p.rooms && by_room(t) && data_of(t) && !data_of(t)->rooms.empty();
    p.how = p.how && has_how(t);
    p.routines = p.routines && has_routines(t);
    bool seen = false;
    for (auto &q : out) seen = seen || (q.rooms == p.rooms && q.how == p.how && q.routines == p.routines);
    if (!seen) out.push_back(p);
  }
  return out;
}

// The keys at the right of the top bar: Locate when the row has no room for it, the view of suction and water when
// the card has no room for them.
struct BarKeys {
  bool locate = false, how = false;
};

// Square and standing glass: one column a hand wide. The map keeps its natural height or half the room, whichever is
// less; a drawn robot may shrink to its least.
inline BarKeys one_column(const Tile &t, const Metrics &m, int x, int y, int w, int h) {
  const int keep = shows_map(t) ? std::max(hero_least(t, m), std::min(hero_natural(t, m, w), h / 2)) : hero_least(t, m);
  for (const Plan &p : plans(t)) {
    auto v = blocks(t, m, p, w, true);
    const int rest = stack_h(v, m.gap) + m.gap;
    if (h - rest < keep || !fits_w(v, w)) continue;
    const int hh = std::min(hero_natural(t, m, w), h - rest), total = hh + rest;
    int cy = y + (h - total) / 2;
    hero(t, x, cy, w, hh, m, false);
    cy += hh + m.gap;
    for (auto &b : v) {
      b.draw(x, cy, w);
      cy += b.h + m.gap;
    }
    return {can_of(t).locate && !locate_in_row(t, w, m, p.rooms), has_how(t) && !p.how};
  }
  // Nothing fits (a very short glass): the hero and the keys.
  hero(t, x, y, w, std::max(hero_least(t, m), h - m.action_h - m.gap), m, false);
  keys(t, x, y + h - m.action_h, w, m, false);
  return {can_of(t).locate && !locate_in_row(t, w, m, false), has_how(t)};
}

// Low landscape glass (under 36 mm for the content): the hero across the width with the state beside the map, and one
// row of keys under it, each an icon over its word: the robot's keys and the views.
inline bool low(int h) { return h < ui::mm(36); }
inline BarKeys low_glass(const Tile &t, const Metrics &m, int x, int y, int w, int h) {
  struct K {
    const char *name, *icon;
    std::string words;
    Does does;
    bool primary = false;
  };
  std::vector<K> ks;
  const Key first = vacuum_model::first_key(t.state, can_of(t)), second = vacuum_model::second_key(t.state, can_of(t));
  if (first != Key::NONE) ks.push_back({"first", look_of(first).icon, look_of(first).words, {first_tap}, true});
  if (second != Key::NONE) ks.push_back({"second", look_of(second).icon, look_of(second).words, {second_tap}});
  if (by_room(t)) ks.push_back({"rooms", ICON_ROOMS, tr(txt::vacuum_by_room), shows_part(view_tap, ROOMS)});
  if (has_routines(t))
    ks.push_back({"routines", ICON_ROUTINES, tr(txt::vacuum_routines), shows_part(view_tap, ROUTINES)});
  const int kh = std::max(ui::touch_min(), ui::px(12) + line_of(m.icons) + ui::px(2) + line_of(m.small) + ui::px(10));
  hero(t, x, y, w, h - kh - m.gap, m, true);
  const int n = static_cast<int>(ks.size());
  if (!n) return {can_of(t).locate, has_how(t)};
  std::vector<int> ws;
  int sum = 0;
  for (auto &k : ks) {
    ws.push_back(text_width(k.words, m.small) + ui::px(16));
    sum += ws.back();
  }
  const int extra = std::max(0, (w - (n - 1) * m.gap - sum) / n);
  int kx = x;
  for (int i = 0; i < n; ++i) {
    const int kw = i == n - 1 ? x + w - kx : ws[i] + extra;
    auto *k = named(
        ks[i].name,
        card_key({.at = {kx, y + h - kh, kw, kh}, .tone = ks[i].primary ? kit::ACCENT : kit::LINED, .radius = m.radius},
                 ks[i].does));
    const uint32_t c = theme::hex(ks[i].primary ? theme::ON_ACCENT : theme::INK);
    const int top = (kh - line_of(m.icons) - ui::px(2) - line_of(m.small)) / 2;
    glyph_centred(k, ks[i].icon, 0, top, kw, line_of(m.icons), m.icons, c);
    kit::words(k, ks[i].words,
               {.x = ui::px(4),
                .y = top + line_of(m.icons) + ui::px(2),
                .w = kw - ui::px(8),
                .font = m.small,
                .ink = c,
                .align = LV_TEXT_ALIGN_CENTER});
    kx += kw + m.gap;
  }
  return {can_of(t).locate, has_how(t)};
}

// Landscape glass: the hero at the left, the blocks at the right; a block that doesn't fit at the right goes under the
// hero when there is room. Start and Dock go under both columns when the right column is too narrow for them.
inline BarKeys two_columns(const Tile &t, const Metrics &m, int x, int y, int w, int h) {
  const int g = ui::mm(5);
  const bool bottom = w * 42 / 100 < keys_side_need(t, m, true);
  const int colh = h - (bottom ? m.action_h + m.gap : 0);
  // Sized for the robot at rest, so nothing moves when it starts; never narrower than its header needs.
  const int want = (colh - 2 * m.in - line_of(m.big) - ui::px(12)) * 22 / 10 + 2 * m.in;
  int lw = std::max(std::clamp(want, w * 45 / 100, w * 62 / 100), header_need(t, m));
  // The right column keeps room for what must stand there: the keys (unless they go under both) and the keys to the
  // views. The map gives way first.
  int need = bottom ? 0 : keys_least(t, m, true);
  if (by_room(t)) need = std::max(need, page_key_need(tr(txt::vacuum_by_room), m));
  if (has_routines(t)) need = std::max(need, page_key_need(tr(txt::vacuum_routines), m));
  lw = std::max(w * 40 / 100, std::min(lw, w - g - need));
  const int rw = std::min(w - lw - g, ui::control_max_width());
  lw = w - rw - g;
  const int rx = x + lw + g, hh = std::min(colh, hero_natural(t, m, lw));
  for (const Plan &p : plans(t)) {
    auto v = blocks(t, m, p, rw, !bottom);
    int ry = 0, ly = hh + m.gap;
    bool ok = true;
    struct At {
      size_t i;
      int x, y, w;
    };
    std::vector<At> at;
    for (size_t i = 0; i < v.size(); ++i) {
      if (ry + v[i].h <= colh && v[i].min_w <= rw) {
        at.push_back({i, rx, ry, rw});
        ry += v[i].h + m.gap;
      } else if (ly + v[i].h <= colh && v[i].min_w <= lw) {
        at.push_back({i, x, ly, lw});
        ly += v[i].h + m.gap;
      } else {
        ok = false;
        break;
      }
    }
    if (!ok) continue;
    const int used = std::max({ry - m.gap, hh, ly - m.gap}), dy = y + (colh - used) / 2;
    hero(t, x, dy, lw, hh, m, false);
    for (auto &a : at) v[a.i].draw(a.x, dy + a.y, a.w);
    if (bottom) keys(t, x, y + h - m.action_h, w, m, p.rooms);
    return {can_of(t).locate && !locate_in_row(t, bottom ? w : rw, m, p.rooms), has_how(t) && !p.how};
  }
  // Nothing fits (very short glass): the hero, the keys and the keys to the views, one above the other.
  hero(t, x, y, lw, colh, m, false);
  int ky = y;
  if (!bottom) {
    keys(t, rx, ky, rw, m, false);
    ky += m.action_h + m.gap;
  } else keys(t, x, y + h - m.action_h, w, m, false);
  for (auto &b : blocks(t, m, Plan{false, false, false}, rw, false))
    if (ky + b.h <= y + colh) {
      b.draw(rx, ky, rw);
      ky += b.h + m.gap;
    }
  return {can_of(t).locate, has_how(t)};
}

inline bool landscape() { return overlay_card::screen_width() * 10 >= overlay_card::screen_height() * 14; }
inline int content_top(const Metrics &m) { return detail_bar::bottom() + ui::px(m.large ? 16 : 8); }
// Whether the card takes the whole glass (a picture's frame, overlay_card): landscape glass with a map, or low glass.
bool wide(const Tile &t) {
  if (!landscape()) return false;
  const Metrics m = metrics();
  return shows_map(t) || low(overlay_card::screen_height() - content_top(m) - m.pad);
}

// ---- The views ----
// The rooms view: Home Assistant's clean by area. A key per floor when the rooms are on more than one; the rooms as
// tiles as large as the room allows (standing: a disc over the name; lying: the disc beside it); the media library's
// pages only when they don't all fit; Home Assistant's empty state when no area is linked yet.
inline void tile_paint(lv_obj_t *o, const Tile &, const CardPart &part) {
  const int at = vacuum_model::place(picks, static_cast<uint8_t>(part.arg));
  set_color(o, LV_STYLE_BG_COLOR, theme::color(at ? theme::ACCENT_TINT : theme::CARD));
  set_number(o, LV_STYLE_BORDER_WIDTH, at ? ui::px(2) : theme::hairline());
  set_color(o, LV_STYLE_BORDER_COLOR, theme::color(at ? theme::ACCENT : theme::LINE));
  if (auto *disc = lv_obj_get_child(o, 0)) {
    set_color(disc, LV_STYLE_BG_COLOR, theme::color(at ? theme::ACCENT : theme::TRACK));
    if (auto *icon = lv_obj_get_child(disc, 0)) set_hidden(icon, at != 0);
    if (auto *n = lv_obj_get_child(disc, 1)) {
      set_hidden(n, at == 0);
      label(n, at ? std::to_string(at) : "");
    }
  }
}

inline void rooms_start_paint(lv_obj_t *o, const Tile &, const CardPart &) {
  paint_state(o, LV_STATE_DISABLED, picks.empty());
  kit::say(o, picks.empty() ? std::string(tr(txt::vacuum_clean))
                            : tr(txt::vacuum_clean) + std::string(" (") + std::to_string(picks.size()) + ")");
}

inline void hint_paint(lv_obj_t *o, const Tile &, const CardPart &) {
  label(o, tr(picks.empty() ? txt::vacuum_pick_rooms : txt::vacuum_order_hint));
}

// Home Assistant's own words when no area is linked yet.
inline void no_rooms_view(const Metrics &m, int x, int y, int w, int h) {
  const int disc = ui::px(m.large ? 64 : 44), words_w = std::min(w, ui::control_max_width());
  const int words_x = x + (w - words_w) / 2;
  const int total = disc + ui::px(16) + line_of(m.big) + ui::px(10) + 2 * line_of(m.text);
  int cy = y + std::max(0, (h - total) / 2);
  auto *c = kit::box(detail_root, {{x + (w - disc) / 2, cy, disc, disc}, theme::TRACK, disc / 2});
  glyph_centred(c, ICON_ROOMS, 0, 0, disc, disc, m.icons, theme::hex(theme::SLATE));
  cy += disc + ui::px(16);
  kit::words(detail_root, tr(txt::vacuum_no_rooms),
             {.x = words_x, .y = cy, .w = words_w, .font = m.big, .align = LV_TEXT_ALIGN_CENTER});
  cy += line_of(m.big) + ui::px(10);
  auto *note = kit::words(
      detail_root, tr(txt::vacuum_no_rooms_how),
      {.x = words_x, .y = cy, .w = words_w, .font = m.text, .ink = theme::MUTED, .align = LV_TEXT_ALIGN_CENTER});
  lv_label_set_long_mode(note, LV_LABEL_LONG_WRAP);
  lv_obj_set_height(note, 2 * line_of(m.text));
}

// The rooms view, planned: the rooms as tiles in a grid, over it the floors, under it the pager, the hint and Start.
struct RoomsView {
  const Tile &t;
  const Metrics &m;
  const Data &d;
  const int x, y, w, h;
  const std::vector<uint8_t> list = vacuum_model::on_floor(d, floor);  // the floor's rooms
  const int n = static_cast<int>(list.size()), g = m.gap;
  const int most_w = std::min(w, ui::control_max_width() * 4 / 3);
  const int disc = ui::px(m.large ? 52 : 36),
            standing_h = ui::px(18) + disc + ui::px(10) + line_of(m.text) + ui::px(18);
  const int floors_h = d.floors.size() > 1 ? m.chip_h + g : 0;
  const bool tight = h < ui::mm(40);  // low glass: no hint, and the pager's keys sit either side of Start
  const int hint_h = tight ? 0 : line_of(m.small) + ui::px(14), foot_h = ui::px(10) + hint_h + m.action_h;
  const int pager_h = tight ? 0 : kit::chip();

  struct Grid {
    bool standing;  // the disc over the name, or beside it
    int tile_h, columns = 1, tile_w = 0, rows = 1;
    bool paged = false;
    int per() const { return rows * columns; }
  };
  Grid grid = choose_grid();
  const int grid_w = grid.columns * (grid.tile_w + g) - g, grid_h = grid.rows * (grid.tile_h + g) - g;
  const int grid_x = x + (w - grid_w) / 2;

  Grid lay(bool standing) const {
    Grid gr{standing, standing ? standing_h : m.key_h};
    int widest = 0;
    for (uint8_t i : list) widest = std::max(widest, text_width(d.rooms[i].name, m.text));
    const int fit = standing ? std::min(4, (most_w + g) / (std::max(widest + ui::px(24), ui::px(120)) + g))
                             : std::min(3, (most_w + g) / (widest + ui::px(84) + g));
    gr.columns = vacuum_model::even_columns(n, std::max(1, fit));
    gr.tile_w = std::min(ui::px(standing ? 200 : 300), (most_w - (gr.columns - 1) * g) / gr.columns);
    const auto rows_in = [&](int room) { return std::max(1, (room + g) / (gr.tile_h + g)); };
    const int room = h - floors_h - foot_h;
    gr.rows = rows_in(room);
    gr.paged = gr.per() < n;
    if (gr.paged) gr.rows = rows_in(room - pager_h - (tight ? 0 : g));
    gr.rows = std::min(gr.rows, (n + gr.columns - 1) / gr.columns);
    return gr;
  }
  // Standing where every room fits, or four of them do; else lying, which takes less height.
  Grid choose_grid() const {
    const Grid gr = lay(true);
    return gr.paged || gr.per() < std::min(n, 4) ? lay(false) : gr;
  }

  // The floors as the lite card's chips: one track, the chosen one blue.
  void floors(int at) const {
    const int fw = std::max(grid_w, std::min(most_w, ui::px(420)));
    std::vector<std::string> names;
    for (const auto &name : d.floors) names.push_back(name.empty() ? "?" : name);
    card_segments({.at = {x + (w - fw) / 2, at, fw, m.chip_h},
                   .labels = names,
                   .chosen = floor,
                   .font = m.text,
                   .smaller = small_font},
                  shows_part(floor_tap));
  }

  // A room: its disc with its icon, or its place in the order once it is picked (tile_paint), and its name.
  void room(uint8_t i, int tx, int ty) const {
    const vacuum_model::Room &r = d.rooms[i];
    const bool up = grid.standing;
    const int tw = grid.tile_w, th = grid.tile_h;
    auto *o = named("room", card_row(detail_root, {.at = {tx, ty, tw, th}, .tone = PAPER_ROW, .radius = m.radius},
                                     shows_part(pick_tap, i)));
    const int size = up ? disc : ui::px(m.large ? 36 : 28);
    const int dx = up ? (tw - size) / 2 : ui::px(12), dy = up ? ui::px(18) : (th - size) / 2;
    auto *c = kit::box(o, {{dx, dy, size, size}, theme::TRACK, size / 2});
    const lv_font_t *icon_font = up ? m.icons : m.small_icons, *number_font = up ? m.big : m.small;
    lv_obj_center(glyph(c, room_glyph(r.icon, icon_font), 0, 0, icon_font, theme::hex(theme::SLATE)));
    kit::words(c, "",
               {.y = (size - line_of(number_font)) / 2,
                .w = size,
                .font = number_font,
                .ink = theme::ON_ACCENT,
                .align = LV_TEXT_ALIGN_CENTER});
    if (up)
      kit::words(o, r.name,
                 {.x = ui::px(6),
                  .y = dy + size + ui::px(10),
                  .w = tw - ui::px(12),
                  .font = m.text,
                  .align = LV_TEXT_ALIGN_CENTER});
    else
      kit::words(o, r.name,
                 {.x = dx + size + ui::px(10),
                  .y = (th - line_of(m.text)) / 2,
                  .w = tw - dx - size - ui::px(20),
                  .font = m.text});
    card_bind(o, t, tile_paint, "", i);
  }
  void rooms(int top) const {
    for (int slot = 0, k = page * grid.per(); slot < grid.per() && k < n; ++slot, ++k)
      room(list[k], grid_x + slot % grid.columns * (grid.tile_w + g), top + slot / grid.columns * (grid.tile_h + g));
  }

  void draw() const {
    const bool pager_row = grid.paged && !tight;
    const int total = floors_h + grid_h + (pager_row ? g + pager_h : 0) + foot_h;
    int cy = y + std::max(0, (h - total) / 2);
    if (floors_h) floors(cy);
    cy += floors_h;
    const int pages = vacuum_model::pages(n, grid.per());
    page = std::clamp(page, 0, pages - 1);
    rooms(cy);
    cy += grid_h;
    if (pager_row) {
      pager(grid_x, cy + g, grid_w, pager_h, page, pages, m);
      cy += g + pager_h;
    }
    foot(cy + ui::px(10), pages);
  }

  // The hint, and Start: between the pager's keys on low glass.
  void foot(int cy, int pages) const {
    int bw = std::min(std::max(grid_w, ui::px(300)), std::min(w, ui::control_max_width())), bx = x + (w - bw) / 2;
    if (!tight)
      card_bind(
          kit::words(detail_root, "",
                     {.x = bx, .y = cy, .w = bw, .font = m.small, .ink = theme::SUBTLE, .align = LV_TEXT_ALIGN_CENTER}),
          t, hint_paint);
    cy += hint_h;
    if (grid.paged && tight) {
      pager_key(bx, cy, m.action_h, false, page == 0, m);
      pager_key(bx + bw - m.action_h, cy, m.action_h, true, page >= pages - 1, m);
      bx += m.action_h + g;
      bw -= 2 * (m.action_h + g);
    }
    auto *start = card_key({.at = {bx, cy, bw, m.action_h},
                            .icon = ICON_PLAY,
                            .words = tr(txt::vacuum_clean),
                            .font = m.text,
                            .icon_font = m.icons,
                            .tone = kit::ACCENT},
                           {clean_picked});
    named("clean rooms", card_bind(start, t, rooms_start_paint));
  }
};

inline void rooms_view(const Tile &t, const Metrics &m, int x, int y, int w, int h) {
  const Data *d = data_of(t);
  if (!d || d->rooms.empty()) return no_rooms_view(m, x, y, w, h);
  floor = std::clamp(floor, 0, std::max(0, static_cast<int>(d->floors.size()) - 1));
  RoomsView{t, m, *d, x, y, w, h}.draw();
}

// The routines view: every routine of the robot as a row, in two columns where the glass is wide enough for two rows
// side by side, and in pages, with the pager, when they don't all fit.
inline void routines_view(const Tile &t, const Metrics &m, int x, int y, int w, int h) {
  const Data *d = data_of(t);
  if (!d) return;
  const int n = static_cast<int>(d->routines.size());
  int widest = 0;
  for (const auto &r : d->routines) widest = std::max(widest, text_width(r.name, m.text));
  const int row_need = 2 * ui::px(12) + ui::px(m.large ? 36 : 28) + ui::px(12) + widest + ui::px(8);
  const int cw = std::min(w, ui::control_max_width() * 4 / 3);
  const int cols = n > 4 && cw >= 2 * std::max(row_need, ui::mm(55)) + m.gap ? 2 : 1;
  const int gw = cols == 2 ? cw : std::min(w, ui::control_max_width());
  const int note = ui::px(12) + line_of(m.small), pager_h = kit::chip();
  int rows = std::max(1, (h - note + ui::px(8)) / (m.row_h + ui::px(8)));
  bool paged = rows * cols < n;
  if (paged) rows = std::max(1, (h - note - pager_h - m.gap + ui::px(8)) / (m.row_h + ui::px(8)));
  const int per = rows * cols, pages = vacuum_model::pages(n, per);
  page = std::clamp(page, 0, pages - 1);
  const int shown = std::min(per, n - page * per), list_h = routines_h(paged ? per : shown, m, cols);
  const int total = list_h + (paged ? m.gap + pager_h : 0) + note;
  int cy = y + std::max(0, (h - total) / 2);
  const int cx = x + (w - gw) / 2;
  routines(*d, cx, cy, gw, m, static_cast<size_t>(page * per), static_cast<size_t>(per), cols);
  cy += list_h;
  if (paged) {
    cy += m.gap;
    pager(cx, cy, gw, pager_h, page, pages, m);
    cy += pager_h;
  }
  kit::words(
      detail_root, tr(txt::vacuum_routines_note),
      {.x = cx, .y = cy + ui::px(12), .w = gw, .font = m.small, .ink = theme::SUBTLE, .align = LV_TEXT_ALIGN_CENTER});
}

inline void how_view(const Tile &t, const Metrics &m, int x, int y, int w, int h) {
  const int cw = std::min(w, ui::control_max_width());
  how(t, x + (w - cw) / 2, y + std::max(0, (h - how_h(t, m)) / 2), cw, m);
}

// ---- The card ----
inline uint32_t card_shape(const Tile &t) {
  Fingerprint f;
  auto add = [&](const std::string &text) {
    f.add(text);
    f.write('|');
  };
  add(t.entity);
  add(std::to_string(t.supported));
  add(t.state);
  f.write(static_cast<uint8_t>('0' + view));
  add(std::to_string(floor));
  add(std::to_string(page));
  add(std::isfinite(t.battery) ? std::to_string(static_cast<int>(std::lround(t.battery))) : "");
  f.write(t.extra().charging ? 'c' : '-');
  f.write(has_line(t) ? 'l' : '-');
  f.write(has_bar(t) ? 'b' : '-');
  vacuum_notices::shape(t, f);
  if (const Data *d = data_of(t)) {
    add(d->map_entity);
    f.write(d->unmapped ? 'u' : '-');
    add(d->error);
    for (const auto &r : d->rooms) {
      add(r.area);
      add(r.name);
      f.write(r.floor);
    }
    for (const auto &n : d->floors) add(n);
    for (const auto &r : d->routines) {
      add(r.entity);
      add(r.name);
    }
  }
  f.write(camera_supported() ? 'p' : '-');
  // What decides the rows of suction and water (vacuum_card_shape of the lite card).
  const uint32_t now = esphome::millis();
  const auto rows = tile_controls::vacuum_rows(t, now);
  f.write(rows.suction);
  f.write(rows.water);
  for (char kind : {'m', 's', 'w'})
    if (const Choice *c = t.choice(kind)) {
      f.write(kind);
      for (const auto &v : c->values) add(v);
      for (const auto &l : c->labels) add(l);
    }
  if (const Choice *mode = t.choice('m')) {
    f.write(static_cast<uint8_t>(tile_controls::vacuum_role(t, now)));
    f.write(tile_controls::shown_value(t, *mode, now).find("smart") != std::string::npos);
  }
  return f.value;
}

void render(const CardPage &page) {
  Tile &t = page.t;
  const int width = page.width, height = page.height;
  lv_obj_t *heading_obj = page.bar.title;
  follow(t);
  if (const Data *d = data_of(t)) vacuum_model::keep_valid(picks, d->rooms.size());
  map_ask = MapAsk{};
  map_picture = nullptr;
  const Metrics m = metrics();
  const int x = m.pad, y = content_top(m), w = width - 2 * m.pad, h = height - y - m.pad;
  // A view of the card: its own name in the bar, the back key returns to the card.
  if (view == NOTICES && !t.extra().notices) view = MAIN;  // the last one was solved while the list was open
  if (view != MAIN) {
    if (heading_obj)
      label(heading_obj, view == NOTICES    ? t.extra().notices->title
                         : view == ROOMS    ? std::string(tr(txt::vacuum_by_room))
                         : view == ROUTINES ? std::string(tr(txt::vacuum_routines))
                                            : std::string(tr(txt::vacuum_suction_water)));
    if (view == ROOMS) rooms_view(t, m, x, y, w, h);
    else if (view == ROUTINES) routines_view(t, m, x, y, w, h);
    else if (view == NOTICES) vacuum_notices::list(t, x, y, w, h);
    else how_view(t, m, x, y, w, h);
    opened.placed = true;
    card_shaped(t, card_shape);
    return;
  }
  BarKeys bar;
  if (landscape() && (shows_map(t) || low(h)))
    bar = low(h) ? low_glass(t, m, x, y, w, h) : two_columns(t, m, x, y, w, h);
  else bar = one_column(t, m, x, y, w, h);
  // The top bar's keys: suction and water at the edge, Locate beside it; the name keeps the room between them.
  detail_bar::Bar keys_bar;
  keys_bar.title = heading_obj;
  int count = 0;
  auto add_key = [&](const char *name, const char *g, Does does) {
    does.waits = false;
    auto *k = kit::key(detail_root, {.at = detail_bar::right_slot(detail_root, count), .icon = g});
    keys_bar.right[count++] = named(name, answers(k, does));
  };
  // What it asks for comes first: the room for a second key at the right goes to how it cleans.
  if (const auto &asks = t.extra().notices) {
    auto *k = kit::key(detail_root, {.at = detail_bar::right_slot(detail_root, count),
                                     .icon = vacuum_notices::ALERT,
                                     .tone = vacuum_notices::tone(asks->rows[0].level)});
    Does does = shows_part(view_tap, NOTICES);
    does.waits = false;
    keys_bar.right[count++] = named("notices", answers(k, does));
  }
  if (bar.how && count < 2) add_key("how", ICON_HOW, shows_part(view_tap, HOW));
  if (bar.locate && count < 2) add_key("locate", ICON_LOCATE, {vacuum_tap, VACUUM_LOCATE});
  if (count) detail_bar::place_title(heading_obj, detail_root, count);
  // An unavailable robot: everything under the robot faded, as Home Assistant's dialog disables its keys.
  if (!t.available()) card_keys_wait(true);
  opened.placed = true;
  card_shaped(t, card_shape);
}

void open_rooms() { open_view(ROOMS); }
// The back key: a view returns to the card; on the card it closes it.
bool back() {
  if (view == MAIN) return false;
  view = MAIN;
  show_card_again();
  return true;
}

// ---- The map's picture (picture_loader.h): wanted while the card shows it ----
inline void map_request(const MapAsk &a) {
  if (inbox.empty()) return;
  // The map at exactly the card's box, within the board's cap as every picture (a picture over it comes smaller and
  // sits in the middle of its place).
  picture_question::Question q;
  q.owner = picture_question::Owner::CARD;
  q.sources = {picture_question::vacuum_source(a.entity)};
  const auto cap = picture_cap();
  const int scale = picture_store::fit_scale(a.w, a.h, cap);
  q.w = std::max(1, picture_store::scaled(a.w, scale));
  q.h = std::max(1, picture_store::scaled(a.h, scale));
  q.cap = cap.bytes;
  q.dark = a.dark;
  q.formats = {"bmp8", "bmp24"};
  picture_question::Place place;
  place.w = q.w;
  place.h = q.h;
  place.fit = picture_question::Fit::EXACT;
  place.ground = a.ground;
  q.places = {place};
  picture_ask(q, "vmap", a.entity, ++vacuum_map_view_id);
  ESP_LOGI("camera", "asked for the map of %s at %dx%d", a.entity.c_str(), q.w, q.h);
}

void picture_want() {
  if (!map_ask.valid() || view != MAIN || !detail_shown() || !tiles_seen() || detail_index >= model.count ||
      model.tiles[detail_index].entity != map_ask.entity)
    return;
  picture_loader::Want want;
  want.key = map_key(map_ask);
  want.tag = "vmap|" + map_ask.entity;
  want.slot = picture_loader::Slot::FULL;
  want.rank = picture_loader::Rank::CARD;
  want.drawn = true;
  const MapAsk ask = map_ask;
  want.ask = [ask] { map_request(ask); };
  const std::string key = want.key;
  want.done = [key](picture_loader::Outcome o) {
    if (o == picture_loader::Outcome::NONE) map_missing = key;
    if ((shows(o) || o == picture_loader::Outcome::NONE) && detail_shown() && detail_index < model.count &&
        !card_repaint(model.tiles[detail_index]))
      refresh_detail(detail_index);
  };
  loader.want(owners::CARD, std::move(want));
}

bool draws(const lv_image_dsc_t *image) {
#if LV_USE_IMAGE
  return map_picture && lv_image_get_src(map_picture) == image;
#else
  (void) image;
  return false;
#endif
}

void forget_pictures() {
#if LV_USE_IMAGE
  if (map_picture) {
    lv_image_set_src(map_picture, nullptr);
    lv_obj_add_flag(map_picture, LV_OBJ_FLAG_HIDDEN);
  }
#endif
  map_shown.clear();
}

// The robot's place came (op "robot"): it drives there on the open card's map.
void moved(const std::string &entity) {
  if (map_robot_canvas && map_ask.entity == entity && detail_index < model.count &&
      model.tiles[detail_index].entity == entity)
    map_robot_paint(map_robot_canvas, model.tiles[detail_index], CardPart{});
}

// The card's objects are deleted (another card is built): nothing here points at them any more.
void card_cleared() {
  map_picture = map_spinner = nullptr;
  map_ask = MapAsk{};
  hits.clear();
}

// The card closed: the views and the picks go, the map's picture may go once nothing draws it.
void closed() {
  if (!map_shown.empty()) picture_retire(map_shown);
  map_shown.clear();
  map_picture = map_spinner = nullptr;
  map_ask = MapAsk{};
  hits.clear();
  view = MAIN;
  picks.clear();
  floor = page = 0;
}

// The card's keys by name and where they are, for the renders (tools/render/host.py) and a diagnosis.
std::string describe() {
  std::string keys;
  for (auto &h : hits) {
    if (!h.obj) continue;
    lv_area_t a;
    lv_obj_get_coords(h.obj, &a);
    keys +=
        std::string(h.name) + "@" + std::to_string((a.x1 + a.x2) / 2) + "," + std::to_string((a.y1 + a.y2) / 2) + ";";
  }
  return "view=" + std::to_string(static_cast<int>(view)) + " keys=" + keys;
}
}  // namespace vacuum_card
}  // namespace runtime_tiles
#endif
