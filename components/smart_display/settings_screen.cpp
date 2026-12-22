// The settings page's drawing (settings_screen.h): a row in its card, the cards of a sheet, the whole page.
//
// Compiled on its own, as page_receiver.cpp and the modules are: every header of this component lands in main.cpp, and
// on Xtensa an l32r reaches a constant at most 256 KB back, so one object file's literal pool must stay within reach of
// all of its code. At release 0.4.114 a row's drawing stood 7.3 KB from that edge on the 4-inch Guition
// (tools/literal_margin.py, the floor is 8 KB: docs/RELEASING.md, "The Xtensa literal range"); here it is 13.9 KB. The
// state and the small helpers stay inline in the header, so every unit that includes it shares them. This unit includes
// its own header alone: with runtime_tiles.h as well it cost the CYD 5 KB of flash, with its header alone 1.5 KB.
// Proven by tools/check.sh --firmware (the literal margin of every build) and tests/test_settings_screen.cpp for the
// logic in the header.
#define SD_GLOBALS_ELSEWHERE  // the globals of the headers are main.cpp's (sd_global.h)
#ifndef ESP_SCREEN_HOST
#include "esphome/core/defines.h"
#endif
#include "settings_screen.h"

namespace settings_screen {

// ---- A row: its start, its end by what it does, and its name between them

// What a row is asked to be.
struct RowSpec {
  const Metrics &m;
  const Page &page;
  uint8_t page_index;
  uint8_t index;  // its row in the page's table; an option's number on a choice's sheet
  Place place;
  int y, w, h;
  bool round;   // the first or the last of its card, whose corners it follows
  bool chosen;  // the part on the glass beside the list, or the option that is set
  bool brief;   // on one line: a part's summary in a word or two at the right
};

// The row while it is made: the room that is left between its start and its end, and what refresh() keeps of it.
struct RowView {
  const RowSpec &s;
  const Row *row;  // none for an option
  Kind kind;
  bool asking, lit;  // `asking`: it waits for a second tap; lit: it stands out in the accent
  lv_obj_t *box;
  Drawn *kept;
  int left, right;  // what is left of its room
  const int between = s.m.pad * 3 / 4, line = lv_font_get_line_height(row_font);

  void take(int width) { right -= width + between; }
  // A value in words at the end of the row, in at most `most` of its room.
  void say(const std::string &words, int width, theme::Role ink = theme::MUTED) {
    kept->value = kit::words(box, words,
                             {.x = right - width,
                              .y = (s.h - line) / 2,
                              .w = width,
                              .font = row_font,
                              .ink = ink,
                              .align = LV_TEXT_ALIGN_RIGHT});
    take(width);
  }
  void mark(const char *icon, theme::Role ink) {
    glyph(box, icon, ink, right - glyph_w(), s.h);
    take(glyph_w());
  }
};

static void row_ground(const RowView &v) {
  const RowSpec &s = v.s;
  const bool segments = v.kind == Kind::choice && v.row && segment_width(s.m, *v.row, s.w - 2 * s.m.pad);
  const bool tappable = s.place != Place::page || v.kind == Kind::page || v.kind == Kind::toggle ||
                        v.kind == Kind::action || (v.kind == Kind::choice && !segments);
  if (s.round) lv_obj_set_style_radius(v.box, std::max(0, s.m.radius - theme::hairline()), 0);
  if (v.lit) {
    lv_obj_set_style_bg_opa(v.box, LV_OPA_COVER, 0);
    theme::ground(v.box, theme::ACCENT);
  } else if (s.chosen && s.place == Place::list) {
    // The part on the glass beside the list: a rounded mark inside its row, as Home Assistant's sidebar marks the page
    // it shows; in the pale accent, or on paper a rim of ink (theme::ground).
    const int inset = ui::px(s.m.large ? 4 : 3);
    kit::box(v.box, {.at = {inset, inset, s.w - 2 * inset, s.h - 2 * inset},
                     .ground = theme::ACCENT_TINT,
                     .radius = std::max(0, s.m.radius - inset),
                     .stands = true});
  }
  if (!tappable) return;
  lv_obj_add_flag(v.box, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_bg_opa(v.box, LV_OPA_COVER, LV_STATE_PRESSED);
  lv_obj_set_style_bg_color(v.box, theme::color(v.lit ? theme::ACCENT_PRESSED : theme::CARD_PRESSED), LV_STATE_PRESSED);
  lv_event_cb_t handler = s.place == Place::list ? list_event : s.place == Place::option ? option_event : row_event;
  lv_obj_add_event_cb(v.box, handler, LV_EVENT_SHORT_CLICKED, (void *) (intptr_t) s.index);
}

// The start: a part's disc in its colour, or a page row's glyph.
static void row_start(RowView &v) {
  if (v.kind != Kind::page || !*v.row->icon) return;
  if (v.row->tone == Tone::none) {
    glyph(v.box, v.row->icon, v.lit ? theme::ON_ACCENT : theme::ROW_ICON, v.left, v.s.h);
    v.left += glyph_w() + v.between;
    return;
  }
  const int size = v.s.m.disc;
  auto *disc = kit::box(v.box, {.at = {v.left, (v.s.h - size) / 2, size, size},
                                .ground = disc_role(v.row->tone),
                                .radius = LV_RADIUS_CIRCLE,
                                .stands = true});
  lv_obj_center(kit::words(disc, v.row->icon, {.font = glyphs(), .ink = theme::ON_ACCENT}));
  v.left += size + v.between;
}

// The capsule a stepper's keys or a choice's segments stand in. They keep clear of its line where the glass draws one
// (on paper, theme::shape_rim), so the two never meet.
static int capsule_inset() { return ui::px(3) + theme::shape_rim(); }
static lv_obj_t *row_capsule(RowView &v, int width) {
  const int h = v.s.m.step_h;
  auto *capsule = kit::box(v.box, {.at = {v.right - width, (v.s.h - h) / 2, width, h},
                                   .ground = theme::TRACK,
                                   .radius = LV_RADIUS_CIRCLE,
                                   .stands = true});
  v.take(width);
  return capsule;
}

static void row_stepper(RowView &v) {
  const int inset = capsule_inset(), size = v.s.m.step_h - 2 * inset, reach = std::max(0, (v.s.h - size) / 2 - inset);
  const int value_w = std::max(v.s.m.step_v, widest_value(*v.row) + ui::px(8)), width = 2 * size + value_w + 2 * inset;
  auto *capsule = row_capsule(v, width);
  const auto key = [&](const char *icon, int x, int way) {
    return step_key(capsule, icon, {x, inset, size, size}, reach, step_event,
                    (void *) (intptr_t) (v.s.index * 2 + way));
  };
  v.kept->minus = key("\U000F0374", inset, 0);
  v.kept->plus = key("\U000F0415", width - inset - size, 1);
  v.kept->value = kit::words(capsule, value_text(*v.row),
                             {.x = inset + size,
                              .y = (v.s.m.step_h - v.line) / 2,
                              .w = value_w,
                              .font = row_font,
                              .align = LV_TEXT_ALIGN_CENTER});
}

// The options side by side, each `width` wide, where they all fit the row.
static void row_segments(RowView &v, int width) {
  const int inset = capsule_inset(), h = v.s.m.step_h - 2 * inset;
  auto *track = row_capsule(v, width * v.row->option_count + 2 * inset);
  for (int i = 0; i < v.row->option_count && i < (int) v.kept->segs.size(); ++i) {
    auto *segment = kit::box(track, {.at = {inset + i * width, inset, width, h}, .radius = LV_RADIUS_CIRCLE});
    lv_obj_add_flag(segment, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_ext_click_area(segment, std::max(0, (v.s.h - v.s.m.step_h) / 2));
    kit::words(segment, option_text(*v.row, i),
               {.y = (h - v.line) / 2, .w = width, .font = row_font, .align = LV_TEXT_ALIGN_CENTER});
    lv_obj_add_event_cb(segment, segment_event, LV_EVENT_SHORT_CLICKED, (void *) (intptr_t) (v.s.index * 8 + i));
    v.kept->segs[i] = segment;
  }
}

static void row_choice(RowView &v) {
  if (const int width = segment_width(v.s.m, *v.row, v.s.w - 2 * v.s.m.pad)) return row_segments(v, width);
  v.mark("\U000F0142", theme::CHEVRON);
  const std::string value = value_text(*v.row);
  v.say(value, std::min(text_width(value, row_font), (v.right - v.left) / 2));
}

// An action's glyph stands at the end of its row, in the accent its name has; a plugin's action may say how it is going
// beside it ("Playing", plugin API 0.3).
static void row_action(RowView &v) {
  if (*v.row->icon) v.mark(v.row->icon, v.lit ? theme::ON_ACCENT : theme::ACCENT);
  if (v.row->own && v.row->own->text)
    v.say(value_text(*v.row), (v.right - v.left) / 2, v.lit ? theme::ON_ACCENT : theme::MUTED);
}

static void row_switch(RowView &v) {
  const Metrics &m = v.s.m;
  v.kept->knob = pill(v.box, v.right - m.switch_w, (v.s.h - m.switch_h) / 2, m.switch_w, m.switch_h,
                      readable(*v.row) && get(*v.row));
  v.take(m.switch_w);
}

static void row_info(RowView &v) {
  const std::string value = value_text(*v.row);
  const int room = v.right - v.left;
  v.say(value, std::min(std::max(text_width(value, row_font), room / 3), room * 3 / 5));
}

// The end: what the row does, from the right.
static void row_end(RowView &v) {
  if (v.s.place == Place::option) {
    if (v.s.chosen) v.mark("\U000F012C", theme::ACCENT);
    else v.take(glyph_w());
    return;
  }
  switch (v.kind) {
    case Kind::page:
      if (v.s.place != Place::list) v.mark("\U000F0142", theme::CHEVRON);
      break;
    case Kind::toggle: row_switch(v); break;
    case Kind::number:
    case Kind::duration:
    case Kind::moment: row_stepper(v); break;
    case Kind::choice: row_choice(v); break;
    case Kind::action: row_action(v); break;
    case Kind::info: row_info(v); break;
    default: break;
  }
}

static std::string row_name(const RowView &v) {
  if (v.s.place == Place::option) return option_text(v.s.page.rows[choosing], v.s.index);
  return v.asking ? confirm_text(*v.row) : label_text(*v.row);
}

static lv_obj_t *row_label(const RowView &v, int y) {
  const theme::Role ink = v.lit ? theme::ON_ACCENT : v.kind == Kind::action ? theme::ACCENT : theme::INK;
  return kit::words(v.box, row_name(v),
                    {.x = v.left, .y = y, .w = std::max(0, v.right - v.left), .font = row_font, .ink = ink});
}

// The name of a part with its summary under it. With nothing to say the name stands alone, in the middle.
static void part_label(RowView &v, const Facts &facts) {
  const auto measure = [](const std::string &words) { return text_width(words, small_font()); };
  const int room = v.right - v.left, top = (v.s.h - v.line - lv_font_get_line_height(small_font())) / 2;
  v.kept->room = room;
  v.kept->sub = kit::words(v.box, summary_line(facts, room, measure),
                           {.x = v.left, .y = top + v.line, .w = room, .font = small_font(), .ink = theme::MUTED});
  const bool says = lv_label_get_text(v.kept->sub)[0];
  v.kept->label = row_label(v, says ? top : (v.s.h - v.line) / 2);
}

static void draw_row(lv_obj_t *card, const RowSpec &s) {
  const bool option = s.place == Place::option;
  const Row *row = option ? nullptr : &s.page.rows[s.index];
  const Kind kind = row ? row->kind : Kind::choice;
  const bool asking = kind == Kind::action && confirm_row == s.index && s.place == Place::page;
  const bool lit = asking || (row && busy_row(*row));
  // A row past what refresh() keeps (24 rows on the glass at once) is drawn all the same and not kept up to date; nor
  // is an option.
  Drawn spare;
  Drawn *kept = !option && drawn_count < drawn.size() ? &drawn[drawn_count++] : &spare;
  *kept = Drawn{};
  kept->page = s.page_index;
  kept->row = s.index;
  kept->lit = lit;
  RowView v{s, row, kind, asking, lit, kit::room(card, {0, s.y, s.w, s.h}), kept, s.m.pad, s.w - s.m.pad};
  kept->box = v.box;
  row_ground(v);
  row_start(v);
  row_end(v);
  if (kind == Kind::page) {
    const Facts facts = summary(row->opens);
    if (!s.brief) return part_label(v, facts);
    const std::string brief = facts.empty() ? std::string() : facts.front().brief;
    const int width = std::min(text_width(brief, row_font), (v.right - v.left) / 2);
    const int right = v.right;
    v.say(brief, width);
    if (!width) v.right = right;
  }
  kept->label = row_label(v, (s.h - v.line) / 2);
}

// The cards of one sheet of a page in a pane `x` to `x + w`: each card's words above it, its rows, the gap between.
void draw_sheet(const Metrics &m, const Page &page, uint8_t page_index, const Visible &v, const Sheet &cards, int x,
                int w, int row_h, Place place, int chosen, bool brief) {
  int y = m.top;
  const lv_font_t *words = m.one_line ? row_font : small_font();
  for (const Piece &piece : cards) {
    if (piece.head >= 0) {
      auto *title = kit::words(root, label_text(page.rows[piece.head]),
                               {.x = x + m.pad,
                                .y = y + m.title_h - lv_font_get_line_height(words) - ui::px(m.large ? 4 : 2),
                                .w = w - 2 * m.pad,
                                .font = words,
                                .ink = theme::MUTED});
      y += m.title_h;
    }
    // The card's hairline is the glass's (theme::hairline: one pixel lit, a line of ink on paper), and its rows lie
    // inside it.
    const int line = theme::hairline(), h = piece.count * row_h + 2 * line;
    auto *card = kit::box(root, {{x, y, w, h}, theme::CARD, m.radius});
    lv_obj_set_style_border_width(card, line, 0);
    lv_obj_set_style_border_color(card, theme::color(theme::LINE), 0);
    for (uint8_t i = 0; i < piece.count; ++i) {
      const uint8_t at = place == Place::option ? (uint8_t) (piece.first + i) : v.rows[piece.first + i];
      const bool round = i == 0 || i + 1 == piece.count;
      draw_row(card, {m, page, page_index, at, place, i * row_h, w - 2 * line, row_h, round, chosen == at, brief});
    }
    y += h + m.gap;
  }
}

void draw() {
  if (!root) return;
  const Metrics m = metrics();
  lv_obj_clean(root);
  drawn_count = 0;

  // On a wide glass the menu is the list beside its first part, and that part is the page open.
  if (m.split && current_page == 0) current_page = shown_part();
  const uint8_t part = current_page;
  const Page &page = page_at(part);
  if (choosing >= page.count) choosing = -1;
  const bool options = choosing >= 0;
  // The top bar of every page a tap opens (detail_bar): the back key and the page's name, or the choice's.
  detail_bar::make(root, options ? label_text(page.rows[choosing]) : page_title(page), {detail_bar::BACK, back_event});
  // The list of parts beside the part, on a wide glass: at most six parts in two cards, which a glass of 12 cm and
  // wider holds at once.
  if (m.split) {
    const Page &menu = pages[0];
    const Visible v = visible(menu);
    const uint8_t selected = page.parent ? page.parent : part;
    int chosen = -1;
    for (uint8_t i = 0; i < menu.count; ++i)
      if (menu.rows[i].kind == Kind::page && menu.rows[i].opens == selected) chosen = i;
    draw_sheet(m, menu, 0, v, v.cards, m.list_x, m.list_w, m.part_h, Place::list, chosen, m.one_line);
  }

  // The page, or the options of a choice.
  Visible v;
  int row_h = m.row_h;
  bool brief = m.one_line;
  if (options) {
    const Row &row = page.rows[choosing];
    v.cards.push_back(Piece{0, row.option_count, -1});
  } else {
    v = visible(page);
    for (uint8_t i : v.rows)
      if (page.rows[i].kind == Kind::page) row_h = m.part_h;
  }
  auto sheets = paginate(v.cards, room_of(m, row_h));
  // Parts take a second line for their summary only where that keeps them on one sheet, or where they need more
  // sheets either way: on a low glass a word or two at their right rather than a part alone on a second sheet.
  if (row_h == m.part_h && !brief && sheets.size() > 1) {
    auto single = paginate(v.cards, room_of(m, m.row_h));
    if (single.size() == 1) {
      sheets = std::move(single);
      row_h = m.row_h;
      brief = true;
    }
  }
  sheet_count = (uint8_t) std::max<size_t>(1, sheets.size());
  sheet = std::min<uint8_t>(sheet, sheet_count - 1);
  if (!sheets.empty() && !sheets[sheet].empty())
    draw_sheet(m, page, part, v, sheets[sheet], m.pane_x, m.pane_w, row_h, options ? Place::option : Place::page,
               options ? (int) get(page.rows[choosing]) : -1, brief);
  refresh();
  // The pager every page shares (page_bar.h), the tile pages' own in the same place across the foot of the glass, so
  // it is the one already learned; on a wide glass it turns the part's sheets.
  if (sheet_count > 1) page_bar::show(page_bar::make(root, pager_step), sheet, sheet_count);
}

}  // namespace settings_screen
