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

// ---- The card: the robot and what it does, its two keys, and how it cleans

struct VacuumCard {
  Tile &t;
  const int width, height, pad;
  const uint32_t now = esphome::millis();
  const bool large = ui::large();
  const Choice *mode, *suction, *water;  // the rows it has
  const bool automatic;                  // the robot itself decides how it cleans: said in a line under the rows
  // A robot with little to set gets its portrait on the small glass too; one with mode and water rows a status row.
  const bool portrait = large || (!mode && !t.choice('w'));
  const bool cleaning = t.state == "cleaning", paused = t.state == "paused", battery = std::isfinite(t.battery);
  const bool names_room = (cleaning || paused || t.state == "returning") && !t.extra().room.empty();
  const lv_font_t *const text = large ? detail_font : (control_font ? control_font : detail_font),
                         *const big = watch_font ? watch_font : detail_font,
                         *const icons = mini_icon_font ? mini_icon_font : detail_font;
  const int text_h = lv_font_get_line_height(text), inner = width - 2 * pad;
  // The heights of its blocks and the room between them; plan_vacuum_card() makes them fit.
  int y = ui::px(large ? 92 : 52), hero_h = ui::px(large ? 108 : 60), action_h = kit::main_key(),
      mode_h = kit::choices(), row_h = kit::choices();
  int gap = ui::px(large ? 12 : 6), step = ui::px(large ? 10 : 6), edge = ui::px(large ? 14 : 0);

  int rows() const { return (suction != nullptr) + (water != nullptr); }
  bool sets_anything() const { return mode || rows(); }
  int settings_height() const {
    const int blocks = (mode != nullptr) + rows();
    return (mode ? mode_h : 0) + rows() * row_h + std::max(0, blocks - 1) * step +
           (automatic ? step + text_h + step : 0);
  }
  int total() const {
    return y + (portrait ? hero_h + gap : text_h + gap + ui::px(4)) + action_h + gap +
           (sets_anything() ? settings_height() + 2 * edge : 0) + ui::px(large ? 18 : 6);
  }
};

inline VacuumCard plan_vacuum_card(const CardPage &page) {
  Tile &t = page.t;
  const uint32_t now = esphome::millis();
  const auto rows = tile_controls::vacuum_rows(t, now);
  const Choice *mode = t.choice('m');
  VacuumCard k{.t = t,
               .width = page.width,
               .height = page.height,
               .pad = page.pad,
               .mode = mode,
               .suction = rows.suction ? t.choice('s') : nullptr,
               .water = rows.water ? t.choice('w') : nullptr,
               .automatic = mode && tile_controls::vacuum_role(t, now) == 'a'};
  // What each block gives up when the glass is shorter than they ask for (a 800 x 480 panel at 217 dpi asked for
  // 550 px). The portrait is the first to give, the keys the last.
  if (k.total() > k.height) {
    const int steps = std::max(0, (k.mode != nullptr) + k.rows() - 1) + (k.automatic ? 2 : 0);
    ui::shrink({{&k.hero_h, ui::px(k.large ? 76 : 48)},
                {&k.step, ui::px(4), std::max(1, steps)},
                {&k.mode_h, ui::touch_min()},
                {&k.row_h, std::max(ui::touch_min() * 3 / 4, k.text_h + ui::px(6)), std::max(1, k.rows())},
                {&k.edge, ui::px(4), 2},
                {&k.action_h, ui::touch_min()},
                {&k.gap, ui::px(4), 3},
                {&k.y, ui::px(k.large ? 64 : 40)}},
               k.total() - k.height);
  }
  return k;
}

// The robot in its state's look, the state large beside it with the room and the battery under it, and Locate.
inline void vacuum_portrait(VacuumCard &k) {
  const Tile &t = k.t;
  const int in = ui::px(k.large ? 12 : 6), robot = std::min(ui::px(k.large ? 84 : 48), k.hero_h - in);
  const int key = std::min(ui::px(48), k.hero_h - ui::px(8)), space = ui::px(k.large ? 6 : 3),
            line = lv_font_get_line_height(k.big);
  // Locate, when the robot can do it (VacuumEntityFeature.LOCATE; unknown features keep the button).
  const bool locate = k.large && (!t.supported || (t.supported & tile_controls::feature::VACUUM_LOCATE));
  auto *hero = detail_card(k.pad, k.y, k.inner, k.hero_h);
  vacuum_robot(hero, in, (k.hero_h - robot) / 2, robot, vacuum_look(t.state));
  const int x = in + robot + ui::px(k.large ? 18 : 12), w = k.inner - x - (locate ? key + 2 * in : in);
  int y = (k.hero_h - line - (k.names_room + k.battery) * (space + k.text_h)) / 2;
  vacuum_badge =
      card_bind(kit::words(hero, vacuum_badge_text(t), {.x = x, .y = y, .w = w, .font = k.big}), t, vacuum_badge_paint);
  y += line + space;
  if (k.names_room) {
    kit::words(hero, t.extra().room, {.x = x, .y = y, .w = w, .font = k.text, .ink = theme::MUTED});
    y += k.text_h + space;
  }
  if (k.battery) vacuum_power(hero, t, x, y, k.text, k.large);
  if (locate)
    card_key({.at = {k.pad + k.inner - in - key - 6, k.y + (k.hero_h - key) / 2, key, key},
              .icon = "\U000F034E",
              .font = k.icons,
              .tone = {theme::TRACK, theme::KEY_PRESSED, theme::SLATE}},
             {vacuum_tap, VACUUM_LOCATE});
  k.y += k.hero_h + k.gap;
}

// On the small glass: a dot in the state's colour, the state (and the room on the way), the battery at the right.
inline void vacuum_status_row(VacuumCard &k) {
  const Tile &t = k.t;
  constexpr int DOT = 8;
  const std::string state = vacuum_badge_text(t);
  const int power_w = k.battery ? vacuum_power(nullptr, t, 0, 0, k.text, false) : 0, x = k.pad + DOT + 10;
  const int words = k.inner - DOT - 10 - power_w - 12, state_w = std::min(words, text_width(state, k.text) + 2);
  kit::box(detail_root, {{k.pad + 2, k.y + (k.text_h - DOT) / 2, DOT, DOT}, vacuum_look(t.state).accent, DOT / 2});
  vacuum_badge = card_bind(kit::words(detail_root, state, {.x = x, .y = k.y, .w = state_w, .font = k.text}), t,
                           vacuum_badge_paint);
  if (k.names_room && words - state_w > 24)
    kit::words(detail_root, " · " + t.extra().room,
               {.x = x + state_w, .y = k.y, .w = words - state_w, .font = k.text, .ink = theme::MUTED});
  if (k.battery) vacuum_power(detail_root, t, k.pad + k.inner - power_w, k.y, k.text, false);
  k.y += k.text_h + k.gap + 4;
}

// Start (or pause, or resume) as the one blue button, dock beside it.
inline void vacuum_keys(VacuumCard &k) {
  const uint16_t words = k.cleaning ? (k.large ? txt::vacuum_pause_cleaning : txt::vacuum_pause)
                         : k.paused ? txt::vacuum_resume
                                    : (k.large ? txt::vacuum_start_cleaning : txt::vacuum_clean);
  const int start_w = k.large ? (k.inner - k.gap) * 2 / 3 : (k.inner - k.gap) / 2;
  card_key({.at = {k.pad, k.y, start_w, k.action_h},
            .icon = k.cleaning ? "\U000F03E4" : "\U000F040A",
            .words = tr(words),
            .font = k.text,
            .icon_font = k.icons,
            .tone = kit::ACCENT},
           {vacuum_tap, k.cleaning ? VACUUM_PAUSE : VACUUM_START});
  card_key({.at = {k.pad + start_w + k.gap, k.y, k.inner - start_w - k.gap, k.action_h},
            .icon = "\U000F05F8",
            .words = tr(txt::vacuum_dock),
            .font = k.text,
            .icon_font = k.icons,
            .tone = kit::LINED},
           {vacuum_tap, VACUUM_DOCK});
  k.y += k.action_h + k.gap;
}

// How it cleans: a row of choices each for the mode, the suction and the water. A large glass groups them on one white
// card; a small one has no room for a card.
inline void vacuum_settings(VacuumCard &k) {
  const int icon_w = ui::px(k.large ? 40 : 26), x = k.pad + k.edge, w = k.inner - 2 * k.edge;
  const kit::Colour track = k.large ? theme::TRACK : theme::CARD, line = k.large ? kit::NONE : kit::Colour(theme::LINE);
  if (k.large) detail_card(k.pad, k.y, k.inner, k.settings_height() + 2 * k.edge);
  k.y += k.edge;
  if (k.mode) {
    vacuum_segments(k.t, *k.mode, {x, k.y, w, k.mode_h}, k.text, track, line);
    k.y += k.mode_h + k.step;
  }
  const auto level = [&](const Choice *row, const char *icon) {
    if (!row) return;
    kit::words(detail_root, icon,
               {.x = x,
                .y = k.y + (k.row_h - lv_font_get_line_height(k.icons)) / 2,
                .w = icon_w,
                .font = k.icons,
                .ink = theme::SUBTLE});
    vacuum_segments(k.t, *row, {x + icon_w, k.y, w - icon_w, k.row_h}, k.text, track, line);
    k.y += k.row_h + k.step;
  };
  level(k.suction, "\U000F0210");
  level(k.water, "\U000F058C");
  if (!k.automatic) return;
  const bool smart = tile_controls::shown_value(k.t, *k.mode, k.now).find("smart") != std::string::npos;
  kit::words(detail_root, tr(smart ? txt::vacuum_robot_chooses : txt::vacuum_per_room),
             {.x = x, .y = k.y, .w = w, .font = k.text, .ink = theme::SUBTLE, .align = LV_TEXT_ALIGN_CENTER});
}

inline void render_vacuum_detail(const CardPage &page) {
  VacuumCard k = plan_vacuum_card(page);
  if (k.portrait) vacuum_portrait(k);
  else vacuum_status_row(k);
  vacuum_keys(k);
  if (k.sets_anything()) vacuum_settings(k);
  else
    kit::words(detail_root, tr(txt::vacuum_auto_suction),
               {.x = k.pad,
                .y = k.y + k.gap,
                .w = k.inner,
                .font = k.text,
                .ink = theme::SUBTLE,
                .align = LV_TEXT_ALIGN_CENTER});
  card_shaped(page.t, vacuum_card_shape);
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
