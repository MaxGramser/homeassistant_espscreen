// The settings page's drawing (settings_screen.h): a row in its card, the cards of a sheet, the whole page.
//
// Compiled on its own, as page_receiver.cpp and the modules are: every header of this component lands in main.cpp, and
// on Xtensa an l32r reaches a constant at most 256 KB back, so one object file's literal pool must stay within reach of
// all of its code. At release 0.4.114 draw_row stood 7.3 KB from that edge on the 4-inch Guition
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

void draw_row(lv_obj_t *card, const Metrics &m, const Page &page, uint8_t page_index, uint8_t index, int y, int w,
              int h, bool round, Place place, bool chosen, bool brief) {
  const Row *rowp = place == Place::option ? nullptr : &page.rows[index];
  const bool asking = rowp && rowp->kind == Kind::action && confirm_row == index && place == Place::page;
  const bool lit = asking || (rowp && busy_row(*rowp));
  // A row past what refresh() keeps (24 rows on the glass at once) is drawn all the same and not kept up to date.
  Drawn spare, *d = nullptr;
  if (place != Place::option) {
    d = drawn_count < drawn.size() ? &drawn[drawn_count++] : &spare;
    *d = Drawn{};
    d->page = page_index;
    d->row = index;
    d->lit = lit;
  }
  auto *box = kit::room(card, {0, y, w, h});
  if (d) d->box = box;
  if (round) lv_obj_set_style_radius(box, std::max(0, m.radius - theme::hairline()), 0);
  const Kind kind = rowp ? rowp->kind : Kind::choice;
  const bool tappable = place != Place::page || kind == Kind::page || kind == Kind::toggle || kind == Kind::action ||
                        (kind == Kind::choice && !segment_width(m, *rowp, w - 2 * m.pad));
  if (lit) {
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    theme::ground(box, theme::ACCENT);
  } else if (chosen && place == Place::list) {
    // The part on the glass beside the list: a rounded mark inside its row, as Home Assistant's sidebar marks the page
    // it shows; in the pale accent, or on paper a rim of ink (theme::ground).
    const int inset = ui::px(m.large ? 4 : 3);
    auto *mark = kit::box(box, {.at = {inset, inset, w - 2 * inset, h - 2 * inset},
                                .ground = theme::ACCENT_TINT,
                                .radius = std::max(0, m.radius - inset),
                                .stands = true});
  }
  if (tappable) {
    lv_obj_add_flag(box, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, LV_STATE_PRESSED);
    lv_obj_set_style_bg_color(box, theme::color(lit ? theme::ACCENT_PRESSED : theme::CARD_PRESSED), LV_STATE_PRESSED);
    lv_event_cb_t handler = place == Place::list ? list_event : place == Place::option ? option_event : row_event;
    lv_obj_add_event_cb(box, handler, LV_EVENT_SHORT_CLICKED, (void *) (intptr_t) index);
  }
  const theme::Role ink = lit ? theme::ON_ACCENT : theme::INK;
  const int between = m.pad * 3 / 4, label_h = lv_font_get_line_height(row_font);
  int left = m.pad, right = w - m.pad;

  // The start: a part's disc in its colour, or a page row's glyph.
  if (rowp && kind == Kind::page && *rowp->icon) {
    if (rowp->tone != Tone::none) {
      auto *disc = kit::box(box, {.at = {left, (h - m.disc) / 2, m.disc, m.disc},
                                  .ground = disc_role(rowp->tone),
                                  .radius = LV_RADIUS_CIRCLE,
                                  .stands = true});
      auto *g = kit::words(disc, rowp->icon, {.font = glyphs(), .ink = theme::ON_ACCENT});
      lv_obj_center(g);
      left += m.disc + between;
    } else {
      glyph(box, rowp->icon, lit ? theme::ON_ACCENT : theme::ROW_ICON, left, h);
      left += glyph_w() + between;
    }
  }

  // The end: what the row does, from the right.
  if (place == Place::option) {
    if (chosen) {
      glyph(box, "\U000F012C", theme::ACCENT, right - glyph_w(), h);
    }
    right -= glyph_w() + between;
  } else if (kind == Kind::page) {
    if (place != Place::list) {
      glyph(box, "\U000F0142", theme::CHEVRON, right - glyph_w(), h);
      right -= glyph_w() + between;
    }
  } else if (kind == Kind::toggle) {
    d->knob =
        pill(box, right - m.switch_w, (h - m.switch_h) / 2, m.switch_w, m.switch_h, readable(*rowp) && get(*rowp));
    right -= m.switch_w + between;
  } else if (kind == Kind::number || kind == Kind::duration || kind == Kind::moment) {
    // The keys keep clear of the pill's line where the glass draws one (on paper, theme::shape_rim), so the two never
    // meet.
    const int inset = ui::px(3) + theme::shape_rim(), size = m.step_h - 2 * inset;
    const int value_w = std::max(m.step_v, widest_value(*rowp) + ui::px(8));
    const int width = 2 * size + value_w + 2 * inset, x = right - width, y0 = (h - m.step_h) / 2;
    auto *capsule = kit::box(
        box, {.at = {x, y0, width, m.step_h}, .ground = theme::TRACK, .radius = LV_RADIUS_CIRCLE, .stands = true});
    const int reach = std::max(0, (h - size) / 2 - inset);
    d->minus =
        step_key(capsule, "\U000F0374", {inset, inset, size, size}, reach, step_event, (void *) (intptr_t) (index * 2));
    d->plus = step_key(capsule, "\U000F0415", {width - inset - size, inset, size, size}, reach, step_event,
                       (void *) (intptr_t) (index * 2 + 1));
    d->value = kit::words(capsule, value_text(*rowp),
                          {.x = inset + size,
                           .y = (m.step_h - label_h) / 2,
                           .w = value_w,
                           .font = row_font,
                           .align = LV_TEXT_ALIGN_CENTER});
    right -= width + between;
  } else if (kind == Kind::choice) {
    const int seg = segment_width(m, *rowp, w - 2 * m.pad);
    if (seg) {
      const int inset = ui::px(3) + theme::shape_rim(), width = seg * rowp->option_count + 2 * inset,
                y0 = (h - m.step_h) / 2;
      auto *track = kit::box(box, {.at = {right - width, y0, width, m.step_h},
                                   .ground = theme::TRACK,
                                   .radius = LV_RADIUS_CIRCLE,
                                   .stands = true});
      for (int i = 0; i < rowp->option_count && i < (int) d->segs.size(); ++i) {
        auto *s =
            kit::box(track, {.at = {inset + i * seg, inset, seg, m.step_h - 2 * inset}, .radius = LV_RADIUS_CIRCLE});
        lv_obj_add_flag(s, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_ext_click_area(s, std::max(0, (h - m.step_h) / 2));
        auto *word = kit::words(
            s, option_text(*rowp, i),
            {.y = (m.step_h - 2 * inset - label_h) / 2, .w = seg, .font = row_font, .align = LV_TEXT_ALIGN_CENTER});
        lv_obj_add_event_cb(s, segment_event, LV_EVENT_SHORT_CLICKED, (void *) (intptr_t) (index * 8 + i));
        d->segs[i] = s;
      }
      right -= width + between;
    } else {
      glyph(box, "\U000F0142", theme::CHEVRON, right - glyph_w(), h);
      right -= glyph_w() + between;
      const std::string value = value_text(*rowp);
      const int value_w = std::min(text_width(value, row_font), (right - left) / 2);
      d->value = kit::words(box, value,
                            {.x = right - value_w,
                             .y = (h - label_h) / 2,
                             .w = value_w,
                             .font = row_font,
                             .ink = theme::MUTED,
                             .align = LV_TEXT_ALIGN_RIGHT});
      right -= value_w + between;
    }
  } else if (kind == Kind::action) {
    // An action's glyph stands at the end of its row, in the accent its name has; a plugin's action may say how it is
    // going beside it ("Playing", plugin API 0.3).
    if (*rowp->icon) {
      glyph(box, rowp->icon, lit ? theme::ON_ACCENT : theme::ACCENT, right - glyph_w(), h);
      right -= glyph_w() + between;
    }
    if (rowp->own && rowp->own->text) {
      const int value_w = (right - left) / 2;
      d->value = kit::words(box, value_text(*rowp),
                            {.x = right - value_w,
                             .y = (h - label_h) / 2,
                             .w = value_w,
                             .font = row_font,
                             .ink = lit ? theme::ON_ACCENT : theme::MUTED,
                             .align = LV_TEXT_ALIGN_RIGHT});
      right -= value_w + between;
    }
  } else if (kind == Kind::info) {
    const std::string value = value_text(*rowp);
    const int value_w = std::min(std::max(text_width(value, row_font), (right - left) / 3), (right - left) * 3 / 5);
    d->value = kit::words(box, value,
                          {.x = right - value_w,
                           .y = (h - label_h) / 2,
                           .w = value_w,
                           .font = row_font,
                           .ink = theme::MUTED,
                           .align = LV_TEXT_ALIGN_RIGHT});
    right -= value_w + between;
  }

  // The name, and under it a part's summary; on one line, a word or two of it at the right.
  const std::string name = place == Place::option ? option_text(page.rows[choosing], index)
                           : asking               ? std::string(confirm_text(*rowp))
                                                  : std::string(label_text(*rowp));
  const theme::Role name_ink = rowp && kind == Kind::action && !lit ? theme::ACCENT : ink;
  if (rowp && kind == Kind::page) {
    const Facts facts = summary(rowp->opens);
    if (brief) {
      const std::string brief = facts.empty() ? std::string() : facts.front().brief;
      const int brief_w = std::min(text_width(brief, row_font), (right - left) / 2);
      d->value = kit::words(box, brief,
                            {.x = right - brief_w,
                             .y = (h - label_h) / 2,
                             .w = brief_w,
                             .font = row_font,
                             .ink = theme::MUTED,
                             .align = LV_TEXT_ALIGN_RIGHT});
      if (brief_w) right -= brief_w + between;
    } else {
      const int sub_h = lv_font_get_line_height(small_font()), top = (h - label_h - sub_h) / 2;
      d->room = right - left;
      auto measure = [](const std::string &s) { return text_width(s, small_font()); };
      d->sub = kit::words(box, summary_line(facts, d->room, measure),
                          {.x = left, .y = top + label_h, .w = d->room, .font = small_font(), .ink = theme::MUTED});
      d->label = kit::words(box, name, {.x = left, .y = top, .w = right - left, .font = row_font, .ink = name_ink});
      if (lv_label_get_text(d->sub)[0]) return;
      lv_obj_set_y(d->label, (h - label_h) / 2);  // nothing to say: the name alone, in the middle
      return;
    }
  }
  auto *label = kit::words(
      box, name,
      {.x = left, .y = (h - label_h) / 2, .w = std::max(0, right - left), .font = row_font, .ink = name_ink});
  if (d) d->label = label;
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
      draw_row(card, m, page, page_index, at, i * row_h, w - 2 * line, row_h, round, place, chosen == at, brief);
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
