// The select card and its parts, also a remote's activities.
//
// The part of the tile renderer that draws this with LVGL. It belongs to runtime_tiles.h's translation unit: it is
// included there in its place and uses what stands before it there (the model, the widgets, the cards' shared
// helpers). ESPHome also includes every header of a component on its own (esphome.h): there this file is empty,
// which is what RUNTIME_TILES_PARTS is for.
// What proves it: web/wasm/test_card_parts.mjs.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
// ---- Select card (firmware 0.3.3) ----
// A select's options as rows of one white card, like a list in Home Assistant's more-info dialog: the option it is
// on stands on the pale accent with a check at its end, a tap on another row chooses that one and shows it at once.
// Wide glass that has more options than one column holds gets a second column (read top to bottom, then the next);
// options that still do not fit go to a next page with the same chevrons and dots as the tile pages (select_page).
inline void select_pager_step(int step) {
  select_page += step;
  redraw_detail();
}

// ---- The select card's parts (docs/CARD_PARTS.md), also a remote's activities ----
// The option the card shows as chosen: a select's state, a remote's activity while it is on.
inline std::string select_current(const Tile &t) {
  if (t.domain() == Domain::REMOTE) return t.state == "on" ? t.extra().activity : std::string();
  return t.state;
}

// A row of a list of choices: the tint and the tick while it is the chosen one; the name leaves the tick its room.
inline constexpr kit::Tone CHOSEN_ROW{theme::ACCENT_TINT, theme::ACCENT_TINT, theme::INK, kit::Tone::NEVER};
inline constexpr kit::Tone OTHER_ROW{theme::ACCENT_TINT, theme::CARD_PRESSED, theme::INK, kit::Tone::NEVER,
                                     LV_OPA_TRANSP};
inline void choice_row_paint(lv_obj_t *row, bool chosen) {
  kit::wear(row, chosen ? CHOSEN_ROW : OTHER_ROW);
  auto *name = lv_obj_get_child(row, 0), *mark = lv_obj_get_child(row, 1);
  if (!name || !mark) return;
  const int side = lv_obj_get_style_x(name, LV_PART_MAIN);
  set_number(name, LV_STYLE_WIDTH,
             chosen ? lv_obj_get_style_x(mark, LV_PART_MAIN) - side - side / 2
                    : lv_obj_get_style_width(row, LV_PART_MAIN) - 2 * side);
  set_hidden(mark, !chosen);
}

// A row of the select card (value: its option).
inline void select_row_paint(lv_obj_t *row, const Tile &t, const CardPart &part) {
  choice_row_paint(row, part.value == select_current(t));
}

// What decides the select card's parts: its options and the page of them it shows. The chosen one is painted.
inline uint32_t select_card_shape(const Tile &t) {
  Fingerprint f;
  auto add = [&](const std::string &text) {
    f.add(text);
    f.write('|');
  };
  add(t.entity);
  add(std::to_string(select_page));
  for (const auto &o : t.extra().options) add(o);
  for (const auto &o : t.extra().option_labels) add(o);
  if (t.domain() == Domain::REMOTE) f.write(t.extra().keypad.empty());
  return f.value;
}

// A list of choices as the select card shows its options (the select card, a remote's activities, a thermostat's row
// with more choices than its segments hold): `values` are what a tap sends, `labels` the words on the rows, row i
// answers with `does` and i added to its number, and `paint` with `arg` lights the chosen row in place. The caller
// gives the card its shape.
inline bool render_choice_list(const Tile &t, const std::vector<std::string> &values,
                               const std::vector<std::string> &labels, const std::string &current, const Does &does,
                               CardPaint paint, intptr_t arg, bool large, int width, int height, int pad, int top) {
  const int n = (int) std::min(values.size(), labels.size());
  if (!n) return false;
  const lv_font_t *text = control_font ? control_font : detail_font,
                  *glyphs = mini_icon_font ? mini_icon_font : detail_font;
  const int row_h = kit::row_key(), inset = ui::px(large ? 6 : 4), gap = ui::px(large ? 4 : 2);
  // Paged, the options end above the pager every page shares across the foot of the glass (page_bar.h).
  const int pager_h = page_bar::height(), card_w = std::min(width - 2 * pad, ui::control_max_width());
  const int room = height - top - pad;
  auto rows_in = [&](int span) { return std::max(1, (span - 2 * inset + gap) / (row_h + gap)); };
  // Two columns once one does not hold every option and each column keeps room for a word of some length.
  const int columns = n > rows_in(room) && card_w >= 2 * ui::px(large ? 200 : 130) + gap ? 2 : 1;
  int rows = rows_in(room);
  const bool paged = n > rows * columns;
  if (paged) rows = rows_in(room - pager_h - gap);
  const int per_page = rows * columns, pages = (n + per_page - 1) / per_page;
  // A list opens on the page of the choice it is on (select_page -1), as Home Assistant's menu opens at it.
  if (select_page < 0) {
    const auto at = std::find(values.begin(), values.begin() + n, current);
    select_page = at == values.begin() + n ? 0 : (int) (at - values.begin()) / per_page;
  }
  select_page = std::clamp(select_page, 0, pages - 1);
  const int first = select_page * per_page, shown = std::min(per_page, n - first);
  // A card of one page is as tall as its rows; a paged card keeps the height of a full page on every page.
  const int used_rows = paged ? rows : (shown + columns - 1) / columns;
  const int card_h = 2 * inset + used_rows * row_h + (used_rows - 1) * gap, x = (width - card_w) / 2;
  auto *card = detail_card(x, top, card_w, card_h);
  const int col_w = (card_w - 2 * inset - (columns - 1) * gap) / columns;
  for (int k = 0; k < shown; ++k) {
    const int i = first + k, c = k / used_rows, r = k % used_rows;
    const bool chosen = values[i] == current;
    auto *row = card_row(card,
                         {.at = {inset + c * (col_w + gap), inset + r * (row_h + gap), col_w, row_h},
                          .tone = chosen ? CHOSEN_ROW : OTHER_ROW,
                          .radius = ui::px(large ? 12 : 8)},
                         {does.tap, does.arg + i, does.when, does.waits});
    const int side = ui::px(large ? 16 : 10), check = lv_font_get_line_height(glyphs);
    auto *name = kit::words(row, labels[i],
                            {.x = side,
                             .y = (row_h - lv_font_get_line_height(text)) / 2,
                             .w = col_w - 2 * side - (chosen ? check + side / 2 : 0),
                             .font = text});
    lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
    lv_obj_remove_flag(name, LV_OBJ_FLAG_CLICKABLE);
    // Every row has its tick, shown on the chosen one, so choosing another is a paint and not a new card.
    auto *mark = kit::words(row, "\U000F012C",
                            {.x = col_w - side - check,
                             .y = (row_h - check) / 2,
                             .w = check,
                             .font = glyphs,
                             .ink = theme::ACCENT_ICON,
                             .align = LV_TEXT_ALIGN_RIGHT});
    lv_obj_remove_flag(mark, LV_OBJ_FLAG_CLICKABLE);
    card_bind(row, t, paint, values[i], arg);
  }
  // The pager every page shares (page_bar.h), across the foot of the glass.
  if (paged) page_bar::show(page_bar::make(detail_root, select_pager_step), select_page, pages);
  return true;
}

// A row of the select card, tapped: the option shows as chosen at once.
inline void select_option(Tile &t, int i) {
  const auto &options = t.extra().options;
  if (i >= (int) options.size()) return;
  const std::string option = options[i];
  // A remote's activity (firmware 0.22.0+) turns it on with that activity, as Home Assistant's dialog does
  // (more-info-remote.ts: remote.turn_on with `activity`).
  if (t.domain() == Domain::REMOTE) {
    if (option != t.extra().activity || t.state != "on")
      wish(t, optimistic::Field::ACTIVITY, option, "remote.turn_on", "activity", option);
  } else if (option != t.state)
    wish(t, optimistic::Field::OPTION, option, t.service("select_option"), "option", option);
}

// Every option of a select, or of a remote's activities, with the one it is on lit.
inline void render_options(const CardPage &page, const std::string &current) {
  const auto &t = page.t;
  // Home Assistant's words on the rows where the app sent them; a tap sends the option itself.
  const auto &options = t.extra().options;
  const auto &labels = t.extra().option_labels.empty() ? options : t.extra().option_labels;
  if (render_choice_list(t, options, labels, current, {select_option, 0, When::WISH}, select_row_paint, 0, ui::large(),
                         page.width, page.height, page.pad, page.top))
    card_shaped(t, select_card_shape);
}

inline void render_select_detail(const CardPage &page) { render_options(page, page.t.state); }
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
