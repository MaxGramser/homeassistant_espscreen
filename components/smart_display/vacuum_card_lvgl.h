// The vacuum card every board has (the module's card with the map is module_vacuum_card).
//
// The part of the tile renderer that draws this with LVGL. It belongs to runtime_tiles.h's translation unit: it is
// included there in its place and uses what stands before it there (the model, the widgets, the cards' shared
// helpers). ESPHome also includes every header of a component on its own (esphome.h): there this file is empty,
// which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: the rules themselves, which are plain C++ without LVGL in vacuum_model.h.
// What proves it: tests/test_vacuum_model.cpp, tests/test_vacuum_card.py.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
// ---- Vacuum card ----
// A robot with its state and battery, the two commands used most, and one block that says how it cleans:
// the cleaning mode, then suction and water. Only the rows the chosen mode uses are shown, and they sit
// below the mode, so a tap never moves the control under the finger. Native shapes and labels only.
// Native shapes keep the robot crisp without image buffers or extra layers.
// The state colour, as Home Assistant colours a vacuum: teal while cleaning, blue on the way back, amber
// when paused, red on an error; a docked or idle robot keeps the card's own blue. `tint` is the halo.
struct VacuumLook {
  uint32_t accent, tint;
};

inline VacuumLook vacuum_look(const std::string &state) {
  using namespace theme::ha;
  const uint32_t accent = state == "cleaning"    ? TEAL
                          : state == "returning" ? BLUE
                          : state == "paused"    ? ORANGE
                          : state == "error"     ? RED
                                                 : SKY;
  // What the colour marks (a dot, the robot's light bar), and the halo under the robot; a robot at rest has the
  // quietest halo.
  return {theme::mark(accent), theme::field(accent, accent == SKY ? 22 : 36)};
}

// A robot seen from above on a halo: a white body with a rim, the laser turret, a light bar in the state colour.
inline void vacuum_robot(lv_obj_t *parent, int x, int y, int size, const VacuumLook &look) {
  auto *halo = kit::box(parent, {{x, y, size, size}, look.tint, size / 2});
  int r = size * 72 / 100, rim = std::max(1, size / 44);
  auto *body = kit::box(halo, {{(size - r) / 2, (size - r) / 2, r, r}, theme::ROBOT_BODY, r / 2});
  // Where a ground needs a line to be a shape (theme::shape_rim) the robot is a drawing in lines.
  rim = std::max<int>(rim, theme::shape_rim());
  lv_obj_set_style_border_width(body, rim, 0);
  lv_obj_set_style_border_color(body, theme::color(theme::ROBOT_RIM), 0);
  int c = r - 2 * rim;
  auto s = [&](int v) { return std::max(1, v * c / 100); };
  theme::rim(kit::box(body, {{s(32), s(10), s(36), s(36)}, theme::ROBOT_TOP, s(18)}), true);
  kit::box(body, {{s(41), s(19), s(18), s(18)}, theme::ROBOT_LENS, s(9)});
  kit::box(body, {{s(31), s(70), s(38), std::max(3, s(7))}, look.accent, s(4)});
}

// A battery like a phone's: outline, level fill (red below 20 %) and a small cap.
inline void vacuum_battery(lv_obj_t *parent, int x, int y, int w, int h, float level) {
  int line = std::max(1, h / 7), fill_w = w - 4 * line,
      fill = std::clamp((int) std::lround(fill_w * level / 100.0f), 0, fill_w);
  auto *shell = kit::box(parent, {{x, y, w, h}, theme::CARD, std::max(2, h / 4)});
  lv_obj_set_style_bg_opa(shell, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(shell, line, 0);
  lv_obj_set_style_border_color(shell, theme::color(theme::BATTERY), 0);
  if (fill)
    kit::box(shell, {{line, line, fill, h - 4 * line},
                     level < 20 ? theme::foreground(theme::ha::ALARM) : theme::hex(theme::SLATE),
                     std::max(1, h / 9)});
  kit::box(parent, {{x + w, y + h * 3 / 10, std::max(2, line + 1), h - 2 * (h * 3 / 10)}, theme::BATTERY, 1});
}

// Battery meter, level and a green bolt while charging, in one row from `x`; returns the row's width.
// Without a parent it only measures.
inline int vacuum_power(lv_obj_t *parent, const Tile &t, int x, int y, const lv_font_t *font, bool large) {
  const lv_font_t *bolt_font = large && watch_icon_font ? watch_icon_font : mini_icon_font;
  std::string percent = screen_text::percent((int) std::lround(t.battery));
  int h = lv_font_get_line_height(font), meter_w = ui::px(large ? 30 : 22), meter_h = ui::px(large ? 15 : 11),
      gap = ui::px(large ? 10 : 6), words = text_width(percent, font);
  int bolt_w = t.extra().charging && bolt_font ? text_width("\U000F0241", bolt_font) : 0;
  int width = meter_w + 3 + gap + words + (bolt_w ? gap / 2 + bolt_w : 0);
  if (!parent) return width;
  vacuum_battery(parent, x, y + (h - meter_h) / 2, meter_w, meter_h, t.battery);
  int px = x + meter_w + 3 + gap;
  kit::words(parent, percent, {.x = px, .y = y, .w = words + 2, .font = font, .ink = theme::MUTED});
  if (bolt_w)
    kit::words(parent, "\U000F0241",
               {.x = px + words + gap / 2,
                .y = y + (h - lv_font_get_line_height(bolt_font)) / 2,
                .w = bolt_w + 2,
                .font = bolt_font,
                .ink = theme::foreground(theme::ha::CHARGING)});
  return width;
}

// The robot's keys: the first in blue, the others beside it. `arg`: the action, by its place in VACUUM_ACTIONS.
enum VacuumAction : int { VACUUM_START, VACUUM_PAUSE, VACUUM_DOCK, VACUUM_LOCATE };
inline void vacuum_tap(Tile &t, int what) {
  static const char *const ACTIONS[] = {"vacuum.start", "vacuum.pause", "vacuum.return_to_base", "vacuum.locate"};
  action(ACTIONS[what], t.entity);
}

// A choice of one of its rows, as a wish (docs/OPTIMISTIC.md): the suction is the vacuum's own, the mode and the water
// selects of its device. `arg`: choice_of(the row's kind, its place).
inline void vacuum_choose(Tile &t, int arg) {
  const Choice *row = t.choice(row_of(arg));
  if (!row || place_of(arg) >= row->values.size()) return;
  const std::string value = row->values[place_of(arg)];
  if (value == row->current) return;
  const auto a = tile_controls::choice_action(t, row->kind, value);
  if (a.valid())
    wish(t, optimistic::Field::VACUUM_ROW, value, a.service, a.key, a.value, row->kind == 's' ? t.entity : row->entity,
         std::string(1, row->kind));
}

// The vacuum's rows: the same control, showing the value just tapped while Home Assistant has not answered.
// A chip of a vacuum row (arg: the row's kind, value: its choice): chosen while it is what the row shows, the value
// just tapped while Home Assistant has not answered.
inline void vacuum_chip_paint(lv_obj_t *segment, const Tile &t, const CardPart &part) {
  const Choice *row = t.choice((char) part.arg);
  if (row) kit::choose(segment, tile_controls::shown_value(t, *row, esphome::millis()) == part.value);
}

inline void vacuum_segments(const Tile &t, const Choice &row, const Rect &at, const lv_font_t *font,
                            kit::Colour track = theme::TRACK, kit::Colour line = kit::NONE) {
  const std::string &chosen = tile_controls::shown_value(t, row, esphome::millis());
  int index = -1;
  for (size_t i = 0; i < row.values.size(); ++i)
    if (row.values[i] == chosen) index = (int) i;
  const auto made = card_segments({.at = at,
                                   .labels = row.labels,
                                   .chosen = index,
                                   .font = font,
                                   .smaller = small_font,
                                   .track = track,
                                   .line = line},
                                  {vacuum_choose, choice_of(row.kind, 0)});
  for (size_t i = 0; i < made.size() && i < row.values.size(); ++i)
    card_bind(made[i], t, vacuum_chip_paint, row.values[i], row.kind);
}

// What the vacuum card's state line says: the wait, a slow wish, or Home Assistant's word.
inline std::string vacuum_badge_text(const Tile &t) {
  const uint32_t now = esphome::millis();
  return t.loading(now)             ? tr(txt::tile_command_sent)
         : wish_slow(t.entity, now) ? tr(txt::tile_updating)
                                    : detail_state(t);
}

// Its line on the open card, or null.
inline lv_obj_t *vacuum_badge = nullptr;
// The card lays its state out with the room and battery beside it, so a new text draws the card again; once Home
// Assistant answered, the new state says enough.
inline void vacuum_badge_tick(Tile &t) {
  if (vacuum_badge && vacuum_badge_text(t) != lv_label_get_text(vacuum_badge)) refresh_detail(detail_index);
}

inline void vacuum_badge_paint(lv_obj_t *line, const Tile &t, const CardPart &) { label(line, vacuum_badge_text(t)); }
// What decides the vacuum card's parts: which rows it has (a mode that only mops has no suction), the state that
// names its keys and its look, the room on the way and the battery. A chip just tapped is painted.
inline bool vacuum_hero(const Tile &t) { return ui::large() || (!t.choice('m') && !t.choice('w')); }
inline uint32_t vacuum_card_shape(const Tile &t) {
  Fingerprint f;
  auto add = [&](const std::string &text) {
    f.add(text);
    f.write('|');
  };
  const uint32_t now = esphome::millis();
  const auto rows = tile_controls::vacuum_rows(t, now);
  add(t.entity);
  add(std::to_string(t.supported));
  add(t.state);
  add(t.extra().room);
  add(std::isfinite(t.battery) ? std::to_string((int) std::lround(t.battery)) : "");
  f.write(rows.suction);
  f.write(rows.water);
  for (char kind : {'m', 's', 'w'})
    if (const Choice *c = t.choice(kind)) {
      f.write(kind);
      for (const auto &v : c->values) add(v);
      for (const auto &l : c->labels) add(l);
    }
  if (const Choice *mode = t.choice('m')) {
    f.write(tile_controls::vacuum_role(t, now));
    f.write(tile_controls::shown_value(t, *mode, now).find("smart") != std::string::npos);
  }
  // The state line of the small card is as wide as its words.
  if (!vacuum_hero(t)) add(vacuum_badge_text(t));
  return f.value;
}

inline void render_vacuum_detail(const CardPage &page) {
  auto &t = page.t;
  const bool large = ui::large();
  const int width = page.width, height = page.height, pad = page.pad;
  uint32_t now = esphome::millis();
  auto rows = tile_controls::vacuum_rows(t, now);
  const Choice *mode = t.choice('m'), *suction = rows.suction ? t.choice('s') : nullptr,
               *water = rows.water ? t.choice('w') : nullptr;
  bool automatic = mode && tile_controls::vacuum_role(t, now) == 'a';
  const lv_font_t *text = large ? detail_font : (control_font ? control_font : detail_font);
  const lv_font_t *big = watch_font ? watch_font : detail_font;
  const lv_font_t *icons = mini_icon_font ? mini_icon_font : detail_font;
  VacuumLook look = vacuum_look(t.state);
  bool cleaning = t.state == "cleaning", paused = t.state == "paused";
  bool battery = std::isfinite(t.battery), on_the_way = cleaning || paused || t.state == "returning";
  int inner = width - 2 * pad, gap = ui::px(large ? 12 : 6),
      radius = lv_obj_get_style_radius(widgets[0].tile, LV_PART_MAIN);
  std::string state = vacuum_badge_text(t);
  // A robot with little to set gets a hero on the small screen too; one with mode and water rows uses a status row.
  bool small_hero = !large && !mode && !t.choice('w');
  int y = ui::px(large ? 92 : 52);
  // The blocks of the card, and what each of them may give up when the glass is shorter than they ask for
  // (a 800 x 480 panel at 217 dpi asked for 550 px). The portrait is the first to give, the keys the last.
  const bool hero_form = large || small_hero;
  int hero_h = ui::px(large ? 108 : 60), action_h = kit::main_key();
  int mode_h = kit::choices(), row_h = kit::choices(), step = ui::px(large ? 10 : 6), edge = ui::px(large ? 14 : 0);
  const int note_h = lv_font_get_line_height(text), line_h = lv_font_get_line_height(text);
  const bool any_row = mode || suction || water;
  auto block_h = [&] {
    return (mode ? mode_h : 0) + (suction ? (mode ? step : 0) + row_h : 0) +
           (water ? ((mode || suction) ? step : 0) + row_h : 0) + (automatic ? step + note_h + step : 0);
  };
  auto total_h = [&] {
    return y + (hero_form ? hero_h + gap : line_h + gap + ui::px(4)) + action_h + gap +
           (any_row ? block_h() + 2 * edge : 0) + ui::px(large ? 18 : 6);
  };
  if (total_h() > height) {
    const int rows_shown = (suction ? 1 : 0) + (water ? 1 : 0);
    const int steps = (suction && mode ? 1 : 0) + (water && (mode || suction) ? 1 : 0) + (automatic ? 2 : 0);
    ui::shrink({{&hero_h, ui::px(large ? 76 : 48)},
                {&step, ui::px(4), std::max(1, steps)},
                {&mode_h, ui::touch_min()},
                {&row_h, std::max(ui::touch_min() * 3 / 4, note_h + ui::px(6)), std::max(1, rows_shown)},
                {&edge, ui::px(4), 2},
                {&action_h, ui::touch_min()},
                {&gap, ui::px(4), 3},
                {&y, ui::px(large ? 64 : 40)}},
               total_h() - height);
  }
  if (hero_form) {
    int robot = std::min(ui::px(large ? 84 : 48), hero_h - ui::px(large ? 12 : 6));
    int edge_hero = ui::px(large ? 12 : 6);
    auto *hero = detail_card(pad, y, inner, hero_h);
    vacuum_robot(hero, edge_hero, (hero_h - robot) / 2, robot, look);
    // Locate, when the robot can do it (VacuumEntityFeature.LOCATE; unknown features keep the button).
    bool locate = large && (!t.supported || (t.supported & tile_controls::feature::VACUUM_LOCATE));
    int key = std::min(ui::px(48), hero_h - ui::px(8)), text_x = edge_hero + robot + (ui::px(large ? 18 : 12)),
        text_w = inner - text_x - (locate ? key + 2 * edge_hero : edge_hero);
    int line = lv_font_get_line_height(big), text_h = lv_font_get_line_height(text), space = ui::px(large ? 6 : 3);
    bool room = on_the_way && !t.extra().room.empty();
    int block = line + (room ? space + text_h : 0) + (battery ? space + text_h : 0), ty = (hero_h - block) / 2;
    vacuum_badge =
        card_bind(kit::words(hero, state, {.x = text_x, .y = ty, .w = text_w, .font = big}), t, vacuum_badge_paint);
    ty += line;
    if (room) {
      ty += space;
      kit::words(hero, t.extra().room, {.x = text_x, .y = ty, .w = text_w, .font = text, .ink = theme::MUTED});
      ty += text_h;
    }
    if (battery) {
      ty += space;
      vacuum_power(hero, t, text_x, ty, text, large);
    }
    if (locate) {
      card_key({.at = {pad + inner - edge_hero - key - 6, y + (hero_h - key) / 2, key, key},
                .icon = "\U000F034E",
                .font = icons,
                .tone = {theme::TRACK, theme::KEY_PRESSED, theme::SLATE}},
               {vacuum_tap, VACUUM_LOCATE});
    }
    y += hero_h + gap;
  } else {
    // Status row: a dot in the state colour, the state (and the room on the way), the battery at the right.
    int line = lv_font_get_line_height(text), dot = 8,
        power_w = battery ? vacuum_power(nullptr, t, 0, 0, text, false) : 0;
    kit::box(detail_root, {{pad + 2, y + (line - dot) / 2, dot, dot}, look.accent, dot / 2});
    int words = inner - dot - 10 - power_w - 12, state_w = std::min(words, text_width(state, text) + 2);
    vacuum_badge = card_bind(kit::words(detail_root, state, {.x = pad + dot + 10, .y = y, .w = state_w, .font = text}),
                             t, vacuum_badge_paint);
    if (on_the_way && !t.extra().room.empty() && words - state_w > 24)
      kit::words(detail_root, " · " + t.extra().room,
                 {.x = pad + dot + 10 + state_w, .y = y, .w = words - state_w, .font = text, .ink = theme::MUTED});
    if (battery) vacuum_power(detail_root, t, pad + inner - power_w, y, text, false);
    y += line + (gap + 4);
  }
  // Start (or pause, or resume) as the one blue button, dock beside it.
  int start_w = large ? (inner - gap) * 2 / 3 : (inner - gap) / 2;
  const char *start_words = tr(cleaning ? (large ? txt::vacuum_pause_cleaning : txt::vacuum_pause)
                               : paused ? txt::vacuum_resume
                                        : (large ? txt::vacuum_start_cleaning : txt::vacuum_clean));
  card_key({.at = {pad, y, start_w, action_h},
            .icon = cleaning ? "\U000F03E4" : "\U000F040A",
            .words = start_words,
            .font = text,
            .icon_font = icons,
            .tone = kit::ACCENT},
           {vacuum_tap, cleaning ? VACUUM_PAUSE : VACUUM_START});
  card_key({.at = {pad + start_w + gap, y, inner - start_w - gap, action_h},
            .icon = "\U000F05F8",
            .words = tr(txt::vacuum_dock),
            .font = text,
            .icon_font = icons,
            .tone = kit::LINED},
           {vacuum_tap, VACUUM_DOCK});
  y += action_h + gap;
  card_shaped(t, vacuum_card_shape);
  if (!mode && !suction && !water) {
    auto *note = kit::words(
        detail_root, tr(txt::vacuum_auto_suction),
        {.x = pad, .y = y + gap, .w = inner, .font = text, .ink = theme::SUBTLE, .align = LV_TEXT_ALIGN_CENTER});
    (void) note;
    return;
  }
  // How it cleans. The Guition groups the rows on one white card; the small screen has no room for a card.
  const int icon_w = ui::px(large ? 40 : 26);
  const int block = block_h();
  const kit::Colour track = large ? theme::TRACK : theme::CARD, line = large ? kit::NONE : kit::Colour(theme::LINE);
  if (large) detail_card(pad, y, inner, block + 2 * edge);
  int x = pad + edge, w = inner - 2 * edge;
  y += edge;
  if (mode) {
    vacuum_segments(t, *mode, {x, y, w, mode_h}, text, track, line);
    y += mode_h + step;
  }
  auto level = [&](const Choice &row, const char *icon) {
    kit::words(detail_root, icon,
               {.x = x,
                .y = y + (row_h - lv_font_get_line_height(icons)) / 2,
                .w = icon_w,
                .font = icons,
                .ink = theme::SUBTLE});
    vacuum_segments(t, row, {x + icon_w, y, w - icon_w, row_h}, text, track, line);
    y += row_h + step;
  };
  if (suction) level(*suction, "\U000F0210");
  if (water) level(*water, "\U000F058C");
  if (automatic) {
    bool smart = tile_controls::shown_value(t, *mode, now).find("smart") != std::string::npos;
    kit::words(detail_root, tr(smart ? txt::vacuum_robot_chooses : txt::vacuum_per_room),
               {.x = x, .y = y, .w = w, .font = text, .ink = theme::SUBTLE, .align = LV_TEXT_ALIGN_CENTER});
  }
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
