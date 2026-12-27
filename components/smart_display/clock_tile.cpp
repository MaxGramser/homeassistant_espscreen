// The clock on a tile, face by face: digits, the classic dial, the calm dial, the flip clock and the library's faces.
// render_clock at the foot picks the one a tile asks for.
//
// Each takes the card's shape: a wide card puts the time, the dial or the flaps at the left with the date beside them,
// a tall one stacks, a full page centres. A part is made once and kept (Widgets::parts, named in clock_part), so a
// minute that passes moves and rewrites what is there.
//
// Compiled on its own, as page_receiver.cpp is: on Xtensa the literal pool of one object file must stay within reach of
// all of its code (docs/RELEASING.md, "The Xtensa literal range"), and main.cpp, where every inline header lands, is at
// that edge.
// What proves it: the comparison of tools/compare_glass.py, tests/test_font_set.py and tests/test_layout_audit.py.
#define SD_GLOBALS_ELSEWHERE  // the globals of the headers are main.cpp's (sd_global.h)
#include "esphome/core/log.h"
#include "runtime_tiles.h"

namespace runtime_tiles {

static esphome::ESPTime now() { return now_time ? now_time() : esphome::ESPTime{}; }

static void hide_face_text(Widgets &w) {
  for (unsigned q = clock_part::TIME; q <= clock_part::AM_PM; ++q) show_part(w, q, false);
}

// ---- The time with its date

// The time column beside or under a dial: the time (with AM/PM after it) over the date. The largest font that fits
// the room, with the date if it fits too; the long date first, then the short one.
struct ClockText {
  const lv_font_t *font = nullptr;
  std::string date;
  int width = 0, height = 0, digits = 0, gap = 0;
};

static ClockText face_text(Widgets &w, const esphome::ESPTime &now, int room_w, int room_h, bool want_date = true) {
  const bool large = ui::large();
  const lv_font_t *fonts[] = {clock_font, watch_value_font, watch_font, w.value_font};
  const lv_font_t *small = w.value_font;
  const std::string time = time_text(now), ampm = am_pm(now);
  int small_top, small_h;
  digit_box(small, small_top, small_h);
  const std::string dates[] = {date_text(now), day_month(now)};
  const int line_gap = ui::px(large ? 9 : 5);
  // A date under a small time looks lost: it only comes with a time at least twice its own height.
  for (int with = want_date ? 1 : 0; with >= 0; --with)
    for (auto *f : fonts) {
      if (!f) continue;
      int top, dh;
      digit_box(f, top, dh);
      if (with && dh < 2 * small_h) continue;
      const int tw = text_width(time, f) + (ampm.empty() ? 0 : ui::px(4) + text_width(ampm, small));
      const int h = dh + (with ? line_gap + small_h : 0);
      // The date's letters below the line (y, p) must fit too.
      if (h + (with ? small->base_line : 0) > room_h || tw > room_w) continue;
      if (!with) return ClockText{f, "", tw, h, dh, line_gap};
      for (const auto &date : dates) {
        const int dw = text_width(date, small);
        if (dw <= room_w) return ClockText{f, date, std::max(tw, dw), h, dh, line_gap};
      }
    }
  return ClockText{};
}

// Place a ClockText with its left edge (align left) or its middle (centred) at x, its top at y.
static void place_face_text(Widgets &w, const ClockText &c, const esphome::ESPTime &now, int x, int y, int room_w,
                            bool centred) {
  const lv_font_t *small = w.value_font;
  const std::string time = time_text(now), ampm = am_pm(now);
  const int tw = text_width(time, c.font), aw = ampm.empty() ? 0 : ui::px(4) + text_width(ampm, small);
  const int tx = centred ? x + (room_w - (tw + aw)) / 2 : x;
  digit_label(w, clock_part::TIME, c.font, tx, y, tw + 2, LV_TEXT_ALIGN_LEFT, time);
  set_hidden(w.parts[clock_part::TIME], false);
  int stop, sh;
  digit_box(small, stop, sh);
  // AM/PM sits on the time's baseline.
  digit_label(w, clock_part::AM_PM, small, tx + tw + ui::px(4), y + c.digits - sh, std::max(1, aw), LV_TEXT_ALIGN_LEFT,
              ampm);
  set_hidden(w.parts[clock_part::AM_PM], ampm.empty());
  const int dw = c.date.empty() ? 1 : text_width(c.date, small) + 2;
  digit_label(w, clock_part::DATE, small, centred ? x + (room_w - dw) / 2 : x, y + c.digits + c.gap, dw,
              LV_TEXT_ALIGN_LEFT, c.date);
  set_hidden(w.parts[clock_part::DATE], c.date.empty());
}

// The largest time that fits, with the date under it when that fits too, centred on the digits themselves (firmware
// 0.3.6+: a 61 px time in a 63 px card no longer hangs 8 px out of it). A one-row card lends the time and date part of
// its padding, as it does a dial.
static void render_digits(Widgets &w, const Tile &t, int width, int height) {
  begin_extra(w, Drawn::DIGITAL, width, height);
  const auto time = now();
  const auto text = face_text(w, time, width, height + face_reach(w, t));
  if (text.font) place_face_text(w, text, time, 0, (height - text.height) / 2, width, true);
  else hide_face_text(w);
}

// ---- The hands of a dial

// A dial's hands from its middle, how long and how thick each is, and the dot they turn on.
struct DialHands {
  float hour, minute, second;
  int hour_width, minute_width, second_width, centre;
};

static void dial_hands(Widgets &w, const esphome::ESPTime &now, int cx, int cy, const DialHands &hands) {
  const int hour_now = now.is_valid() ? now.hour % 12 : 0, minute_now = now.is_valid() ? now.minute : 0;
  const float hour = hour_angle(hour_now + minute_now / 60.0f), minute = minute_angle(minute_now);
  w.points[0] = w.points[2] = {(lv_value_precise_t) cx, (lv_value_precise_t) cy};
  w.points[1] = on_dial(cx, cy, hands.hour, hour);
  w.points[3] = on_dial(cx, cy, hands.minute, minute);
  part_line(w, clock_part::HOUR_HAND, w.points, 2, hands.hour_width);
  part_line(w, clock_part::MINUTE_HAND, w.points + 2, 2, hands.minute_width);
  part_dot(w, clock_part::CENTRE, cx - hands.centre / 2, cy - hands.centre / 2, hands.centre);
  // A thin red second hand with a short tail, under the centre dot; tick() moves it every second.
  w.hand_cx = cx;
  w.hand_cy = cy;
  w.hand_r = int(hands.second);
  w.hand_width = hands.second_width;
  const bool new_hand = !w.parts[clock_part::SECOND_HAND];
  second_hand(w, now);
  if (new_hand) lv_obj_move_to_index(w.parts[clock_part::SECOND_HAND], lv_obj_get_index(w.parts[clock_part::CENTRE]));
}

// A mark on a dial that was another kind of part before (a numeral is a label, a stroke a line) makes room for the new
// one.
static void drop_part(Widgets &w, unsigned i) {
  lv_obj_delete(w.parts[i]);
  w.parts[i] = nullptr;
}

static void stroke(Widgets &w, unsigned hour, int cx, int cy, float from, float to, int thick) {
  auto *line = w.points + 4 + 2 * hour;
  line[0] = on_dial(cx, cy, from, hour_angle(hour));
  line[1] = on_dial(cx, cy, to, hour_angle(hour));
  part_line(w, hour, line, 2, thick);
}

// ---- The classic dial: index strokes (numerals at 12, 3, 6 and 9 on a large card) with hour and minute hands, and the
// date beside it: a calendar block on a single card, the digital time over the date on a wide one.

struct Dial {
  Widgets &w;
  esphome::ESPTime now;
  int width, height;
  const bool large = ui::large();
  const lv_font_t *big = clock_font ? clock_font : watch_value_font ? watch_value_font : w.value_font;
  // The card's own name font, not the name label's: a card that showed a centred name before (a tall on/off card)
  // left its label in that card's font, and a card reused for another page kept it (firmware 0.3.2).
  const lv_font_t *small = w.title_font;
  // The large values' font, for a compact card's day and month.
  const lv_font_t *compact = watch_value_font ? watch_value_font : w.value_font;
  int size = 0;           // of the dial
  bool with_date = true;  // there is room beside it

  std::string day() const { return now.is_valid() ? std::to_string(now.day_of_month) : "--"; }
  int beside() const {
    return size + (w.wide ? ui::px(large ? 16 : 8) : ui::px(large ? 10 : 6));
  }  // where the date starts
};

// The time beside a wide dial: on a card lower than the clock's own line (a fine grid, firmware 0.53.0+) the largest
// step whose line fits.
static const lv_font_t *time_beside(const Dial &d) {
  if (lv_font_get_line_height(d.big) <= d.height) return d.big;
  for (auto *f : {watch_value_font, watch_font, d.w.value_font})
    if (f && lv_font_get_line_height(f) <= d.height) return f;
  return d.big;
}

// Under it the date, only when both lines fit the card's height.
static bool date_under(const Dial &d, const lv_font_t *time) {
  return lv_font_get_line_height(time) + 2 + lv_font_get_line_height(d.small) <= d.height;
}

static int date_width(const Dial &d) {
  if (d.w.wide) {
    const auto *time = time_beside(d);
    return std::max(text_width(time_text(d.now), time),
                    date_under(d, time) ? text_width(date_text(d.now), d.small) : 0);
  }
  if (!d.large) return text_width(day_month(d.now), d.compact);
  return std::max(text_width(weekday_text(d.now), d.w.value_font),
                  text_width(d.day(), d.big) + 6 + text_width(month_short(d.now), d.small));
}

static Dial plan_dial(Widgets &w, int width, int height) {
  Dial d{w, now(), width, height};
  // The dial keeps the same size with or without a card behind it.
  d.size = std::min(height, width);
  if (w.full) return d;
  // A single card keeps the dial of the profile's card when it grows without the page bar (firmware 0.2.69+), so the
  // calendar block beside it keeps its room; the dial stays in the card's middle.
  if (!w.wide) d.size = std::min(d.size, w.base_height - (tile_height(w) - height));
  d.with_date = width - d.beside() >= date_width(d);
  return d;
}

static void dial_marks(const Dial &d, int cx, int cy) {
  Widgets &w = d.w;
  const int outer = d.size / 2 - 1;
  // Numerals replace the four cardinal strokes on a dial with room for them (firmware 0.35.0): the 12 and the 3 stand a
  // ring's radius apart either way, so a ring shorter than a numeral's box (a 4-inch with four rows) puts them on top
  // of each other, and the dial keeps its strokes instead.
  const int box = lv_font_get_line_height(w.value_font) + 4, ring = outer - 11;
  const bool numerals = d.large && ring >= box + ui::px(2);
  for (unsigned i = 0; i < clock_part::MARKS; ++i) {
    const bool cardinal = i % 3 == 0;
    // Its successor is made below without a colour; the palette pass paints it (paint_again, as the calm dial does).
    if (cardinal && w.parts[i] && lv_obj_check_type(w.parts[i], &lv_label_class) != numerals) {
      drop_part(w, i);
      w.paint_again();
    }
    if (cardinal && numerals) {
      const float a = hour_angle(i);
      part_label(w, i, w.value_font, cx + std::lround(ring * sinf(a)) - box / 2,
                 cy - std::lround(ring * cosf(a)) - box / 2, box, LV_TEXT_ALIGN_CENTER,
                 i == 0 ? "12" : std::to_string(i));
      continue;
    }
    const int length = ui::px(cardinal ? (d.large ? 9 : 5) : (d.large ? 5 : 3));
    stroke(w, i, cx, cy, outer, outer - length, ui::px(cardinal ? (d.large ? 3 : 2) : (d.large ? 2 : 1)));
  }
}

static void time_and_date(const Dial &d) {
  const auto *font = time_beside(d);
  const bool date = date_under(d, font);
  const int line = lv_font_get_line_height(font), text_h = line + (date ? 2 + lv_font_get_line_height(d.small) : 0);
  const int x = d.beside(), y = std::max(0, (d.height - text_h) / 2);
  part_label(d.w, clock_part::TIME, font, x, y, d.width - x, LV_TEXT_ALIGN_CENTER, time_text(d.now));
  part_label(d.w, clock_part::DATE, d.small, x, date ? y + line + 2 : y, d.width - x, LV_TEXT_ALIGN_CENTER,
             date ? date_text(d.now) : "");
}

// The weekday over a big day number with the short month beside it. It has to fit the card's height: on a board with
// more rows than its size table was drawn for, the weekday and a big number are together taller than the cell and the
// number was cut off at the bottom. The weekday goes first, then the number takes the smaller font; the day and the
// month never go, they are what a calendar is for.
static void calendar_block(const Dial &d) {
  Widgets &w = d.w;
  const int x = d.beside(), room = std::max(1, d.width - x), week_line = lv_font_get_line_height(w.value_font);
  const bool weekday = week_line + lv_font_get_line_height(d.big) <= d.height;
  const lv_font_t *font = weekday || lv_font_get_line_height(d.big) <= d.height ? d.big : w.value_font;
  const int week_h = weekday ? week_line : 0;
  const int top = std::max(0, int(d.height - week_h - lv_font_get_line_height(font)) / 2);
  if (weekday)
    part_label(w, clock_part::WEEKDAY, w.value_font, x, top, room, LV_TEXT_ALIGN_CENTER, weekday_text(d.now));
  else show_part(w, clock_part::WEEKDAY, false);
  const std::string day = d.day(), month = month_short(d.now);
  const int gap = 6, day_w = text_width(day, font);
  const int day_x = x + std::max(0, (room - (day_w + gap + text_width(month, d.small))) / 2), day_y = top + week_h;
  part_label(w, clock_part::DATE, font, day_x, day_y, std::min(room, day_w + 2), LV_TEXT_ALIGN_LEFT, day);
  // Both baselines line up: LVGL measures base_line from the bottom of the line box.
  const int month_x = day_x + day_w + gap;
  const int month_y = day_y + (font->line_height - font->base_line) - (d.small->line_height - d.small->base_line);
  part_label(w, clock_part::MONTH, d.small, month_x, std::max(0, month_y), std::max(1, x + room - month_x),
             LV_TEXT_ALIGN_LEFT, month);
}

static void render_dial(Widgets &w, int width, int height) {
  begin_extra(w, w.wide ? Drawn::ANALOG : Drawn::ANALOG_DATE, width, height);
  const Dial d = plan_dial(w, width, height);
  // In the middle of a full page, and of a card without room for the date.
  const int left = w.full || !d.with_date ? (width - d.size) / 2 : 0, cx = left + d.size / 2, cy = height / 2;
  const int radius = d.size / 2 - ui::px(d.large ? 4 : 2);
  dial_marks(d, cx, cy);
  dial_hands(w, d.now, cx, cy,
             {.hour = radius * 0.52f,
              .minute = radius * 0.82f,
              .second = float(radius),
              .hour_width = ui::px(d.large ? 5 : 3),
              .minute_width = ui::px(d.large ? 3 : 2),
              .second_width = ui::px(d.large ? 2 : 1),
              .centre = ui::px(d.large ? 8 : 4)});
  if (w.full) {
    part_label(w, clock_part::TIME, d.big, 0, 0, 1, LV_TEXT_ALIGN_CENTER, "");
    part_label(w, clock_part::DATE, d.small, 0, 0, 1, LV_TEXT_ALIGN_CENTER, "");
    return;
  }
  // What does not fit is left out of the card: the date labels hide, nothing else moves.
  for (unsigned q = clock_part::TIME; q <= clock_part::AM_PM; ++q)
    if (w.parts[q]) set_hidden(w.parts[q], !d.with_date);
  if (!d.with_date) return;
  if (w.wide) time_and_date(d);
  else if (d.large) calendar_block(d);
  // Compact cards: "13 sep" in the large values' font beside the dial.
  else
    part_label(w, clock_part::DATE, d.compact, d.beside(),
               std::max(0, int(height - lv_font_get_line_height(d.compact)) / 2), std::max(1, width - d.beside()),
               LV_TEXT_ALIGN_CENTER, day_month(d.now));
}

// ---- The calm dial ("dial", firmware 0.3.6+): a filled disc with four strokes and eight dots and no numerals, so it
// reads at any size.

// Where the dial and the time go, always inside the card's padding like the content of every other card (firmware
// 0.44.0; before, a one-row card's dial reached into the padding and stood against the card's edge).
struct CalmPlan {
  ClockText text;  // no font: the dial alone
  int dial = 0, cx = 0, cy = 0, tx = 0, ty = 0, room = 0;
  bool centred = false;
};

struct CalmCard {
  Widgets &w;
  esphome::ESPTime now;
  int width, height;
  bool big;  // more rows or a page
  int gap = ui::px(ui::large() ? 16 : 8);

  // On a card of more rows or a page the padding is small beside the dial, so the dial keeps an eighth of its size as
  // air as well; a one-row card's padding is air enough.
  int airy(int size) const { return big ? size * 7 / 8 : size; }
};

static CalmPlan calm_beside(const CalmCard &c) {
  CalmPlan p;
  const int size = c.airy(c.height);
  p.text = face_text(c.w, c.now, c.width - size - c.gap, c.height);
  if (!p.text.font) return p;
  p.dial = size;
  p.cy = c.height / 2;
  p.ty = (c.height - p.text.height) / 2;
  p.room = c.width - size - c.gap;
  // What is left beside the time is shared: the dial and the text move in together as one group.
  const int spare = std::min(std::max(0, p.room - p.text.width) / 2, c.gap);
  p.cx = size / 2 + spare;
  p.tx = size + c.gap + 2 * spare;
  p.room -= 2 * spare;
  return p;
}

static CalmPlan calm_above(const CalmCard &c) {
  CalmPlan p;
  p.text = face_text(c.w, c.now, c.width, c.height - std::min(c.width, c.height) * 60 / 100 - c.gap);
  if (!p.text.font) return p;
  // Under the dial the date's letters below the line count too, or they touch the card's edge.
  const int below = p.text.date.empty() ? 0 : c.w.value_font->base_line;
  p.dial = c.airy(std::min(c.width, c.height - p.text.height - below - c.gap));
  const int top = (c.height - p.dial - c.gap - p.text.height - below) / 2;
  p.cx = c.width / 2;
  p.cy = top + p.dial / 2;
  p.ty = top + p.dial + c.gap;
  p.room = c.width;
  p.centred = true;
  return p;
}

// Beside the time on a card wider than tall, above the time on a tall card or a page, alone when neither leaves room. A
// card of more rows takes whichever of the two draws the time larger, and of two equal times the larger dial: a
// near-square card (2x3 on the 10.1-inch) put a dial as tall as the card beside a time in the smallest step.
static CalmPlan plan_calm(const CalmCard &c) {
  CalmPlan plan;
  if (c.w.full || c.height > c.width * 9 / 10) plan = calm_above(c);
  else {
    plan = calm_beside(c);
    if (c.big || !plan.text.font) {
      const CalmPlan above = calm_above(c);
      const bool larger =
          above.text.digits > plan.text.digits || (above.text.digits == plan.text.digits && above.dial > plan.dial);
      if (!plan.text.font || (above.text.font && larger)) plan = above;
    }
  }
  if (!plan.text.font) {
    plan.dial = c.airy(std::min(c.width, c.height));
    plan.cx = c.width / 2;
    plan.cy = c.height / 2;
  }
  return plan;
}

// Four strokes at 12, 3, 6 and 9 and a dot at every other hour, all inside the disc.
static void calm_marks(Widgets &w, int cx, int cy, float R) {
  const float inset = std::max(2.0f, R * 0.09f), length = std::max(3.0f, R * 0.22f);
  const int thick = std::max(2, int(R * 0.08f + 0.5f)), dot = std::max(2, int(R * 0.075f + 0.5f));
  for (unsigned i = 0; i < clock_part::MARKS; ++i) {
    if (i % 3 == 0) {
      if (w.parts[i] && !lv_obj_check_type(w.parts[i], &lv_line_class)) drop_part(w, i);
      stroke(w, i, cx, cy, R - inset, R - inset - length, thick);
    } else {
      const float r = R - inset - length * 0.3f, a = hour_angle(i);
      part_dot(w, i, int(cx + r * sinf(a) + 0.5f) - dot / 2, int(cy - r * cosf(a) + 0.5f) - dot / 2, dot);
    }
  }
}

static void render_calm_dial(Widgets &w, const Tile &t, int width, int height) {
  begin_extra(w, Drawn::CALM, width, height);
  // The disc goes first, so everything else is drawn over it.
  part_dot(w, clock_part::DISC, 0, 0, 1);
  const CalmCard card{w, now(), width, height, w.full || t.row_span() > 1};
  const CalmPlan plan = plan_calm(card);
  if (plan.text.font) place_face_text(w, plan.text, card.now, plan.tx, plan.ty, plan.room, plan.centred);
  else hide_face_text(w);
  const float R = plan.dial / 2.0f - 1;
  const int cx = plan.cx, cy = plan.cy;
  kit::place(w.parts[clock_part::DISC], {cx - int(R), cy - int(R), int(R) * 2, int(R) * 2});
  calm_marks(w, cx, cy, R);
  dial_hands(w, card.now, cx, cy,
             {.hour = R * 0.5f,
              .minute = R * 0.78f,
              .second = R * 0.9f,
              .hour_width = std::max(3, int(R * 0.16f + 0.5f)),
              .minute_width = std::max(2, int(R * 0.11f + 0.5f)),
              .second_width = std::max(1, int(R * 0.045f + 0.5f)),
              .centre = std::max(5, int(R * 0.26f + 0.5f))});
}

// ---- The flip clock ("flip", firmware 0.3.6+): hours and minutes on two flaps.

static lv_obj_t *part_rect(Widgets &w, unsigned i, int x, int y, int width, int height, int radius) {
  auto *&p = w.parts[i];
  if (!p) {
    p = kit::room(w.extra);
    lv_obj_set_style_bg_opa(p, LV_OPA_COVER, 0);
  }
  lv_obj_set_style_radius(p, radius, 0);
  kit::place(p, {x, y, std::max(1, width), std::max(1, height)});
  return p;
}

struct Flip {
  Widgets &w;
  esphome::ESPTime now;
  int width, height;
  const lv_font_t *small = w.value_font;
  const std::string ampm = am_pm(now);
  const int ampm_w = ampm.empty() ? 0 : text_width(ampm, small);
  int small_top = 0, small_h = 0;  // the digits of the small font (digit_box)
  char digits[2][4] = {"--", "--"};
};

static Flip flip_of(Widgets &w, int width, int height) {
  Flip f{w, now(), width, height};
  digit_box(f.small, f.small_top, f.small_h);
  if (!f.now.is_valid()) return f;
  if (screen_settings::current.clock_24h) snprintf(f.digits[0], sizeof(f.digits[0]), "%02d", f.now.hour);
  else snprintf(f.digits[0], sizeof(f.digits[0]), "%d", f.now.hour % 12 ? f.now.hour % 12 : 12);
  snprintf(f.digits[1], sizeof(f.digits[1]), "%02d", f.now.minute);
  return f;
}

// The two flaps' digits in the largest font that fits them, and the flaps' own size; no font: none fits.
struct Flaps {
  const lv_font_t *font = nullptr;
  int w = 0, h = 0, gap = 0;
  int digits_h = 0;
};

// Shows or hides all there is of a flip clock; without room for its digits it shows nothing.
static bool show_flaps(Widgets &w, bool fits) {
  for (unsigned q = 0; q < clock_part::FLIP_PARTS; ++q)
    if (w.parts[q]) set_hidden(w.parts[q], !fits);
  if (!fits) hide_face_text(w);
  return fits;
}

// One flap: its digits on it and the seam across its middle (parts 0 and 1, 2 and 3, 4 and 5).
static void flap(const Flip &f, const Flaps &size, unsigned i, int x, int y, int radius, int seam) {
  part_rect(f.w, i, x, y, size.w, size.h, radius);
  digit_label(f.w, clock_part::FLIP_DIGITS + i, size.font, x, y + (size.h - size.digits_h) / 2, size.w,
              LV_TEXT_ALIGN_CENTER, f.digits[i]);
  part_rect(f.w, clock_part::FLIP_SEAMS + i, x, y + size.h / 2 - seam / 2, size.w, seam, 0);
}

// A card as wide as two columns and two rows or more, or a whole page (firmware 0.17.0+): the two flaps share its
// width, and one line under them carries the day at the left and AM or PM at the right. The digits are the board's
// display step (looks/shared/digits.yaml), else the largest digit step that fits a flap.
static void flip_large(const Flip &f) {
  Widgets &w = f.w;
  // The flaps keep room above them and under the day's line, so on a low card (a compact look) they never touch its
  // edge: at least 6 px, a twentieth of the card on a taller one.
  const int line_gap = ui::px(ui::large() ? 12 : 6), air = std::max(ui::px(6), f.height / 20);
  Flaps flaps;
  flaps.gap = std::max(ui::px(6), f.width / 36);
  flaps.w = (f.width - flaps.gap) / 2;
  flaps.h = std::min(f.height - 2 * air - line_gap - f.small_h, flaps.w * 92 / 100);
  flaps.font = largest_digits("88", flaps.w * 88 / 100, flaps.h * 72 / 100);
  if (!show_flaps(w, flaps.font)) return;
  int top;
  digit_box(flaps.font, top, flaps.digits_h);
  const int y = (f.height - (flaps.h + line_gap + f.small_h)) / 2, line_y = y + flaps.h + line_gap;
  for (unsigned i = 0; i < 2; ++i)
    flap(f, flaps, i, i * (flaps.w + flaps.gap), y, std::max(ui::px(4), flaps.h / 12), std::max(1, flaps.h / 60));
  digit_label(w, clock_part::DATE, f.small, 0, line_y, std::max(1, f.width - f.ampm_w - ui::px(8)), LV_TEXT_ALIGN_LEFT,
              weekday_text(f.now) + " " + day_month(f.now));
  set_hidden(w.parts[clock_part::DATE], false);
  digit_label(w, clock_part::FLIP_AM_PM, f.small, f.width - f.ampm_w - 2, line_y, f.ampm_w + 2, LV_TEXT_ALIGN_RIGHT,
              f.ampm);
  set_hidden(w.parts[clock_part::FLIP_AM_PM], f.ampm.empty());
  show_part(w, clock_part::TIME, false);
  show_part(w, clock_part::AM_PM, false);
}

// The largest digits whose flaps fit, side by side or one over the other. A flap is as tall as the room allows and a
// little wider than tall; `reach` is how far a row may go into the card's padding.
static Flaps fit_flaps(const Flip &f, bool stacked, int reach) {
  for (auto *font : {setpoint_font, clock_font, watch_value_font, watch_font, f.w.value_font}) {
    if (!font) continue;
    Flaps flaps;
    int top;
    digit_box(font, top, flaps.digits_h);
    flaps.font = font;
    flaps.h = std::min(f.height + 2 * reach, flaps.digits_h * 100 / 62);
    flaps.gap = std::max(ui::px(3), flaps.h / 12);
    if (stacked) flaps.h = std::min(flaps.h, (f.height - flaps.gap) / 2);
    if (flaps.digits_h > flaps.h * 72 / 100) continue;
    flaps.w = std::max(text_width("88", font) + flaps.digits_h * 6 / 10, flaps.h * 108 / 100);
    const int need = (stacked ? flaps.w : 2 * flaps.w + flaps.gap) + (f.ampm_w ? ui::px(6) + f.ampm_w : 0);
    if (need - 2 * reach <= f.width) return flaps;
  }
  return {};
}

// A smaller card takes the flaps in a row or a column, whichever makes them larger. The date stands beside a row, the
// weekday over the day and month, or on one line under a column, where there is room.
static void flip_small(const Flip &f, const Tile &t) {
  Widgets &w = f.w;
  const Flaps row = fit_flaps(f, false, face_reach(w, t)), column = fit_flaps(f, true, 0);
  const bool stacked = column.font && column.h > row.h * 11 / 10;
  const Flaps &flaps = stacked ? column : row;
  if (!show_flaps(w, flaps.font)) return;
  const int reach = stacked ? 0 : face_reach(w, t);
  const int gap = ui::px(ui::large() ? 16 : 8), line_gap = ui::px(ui::large() ? 9 : 5);
  const int flaps_w = stacked ? flaps.w : 2 * flaps.w + flaps.gap,
            flaps_h = stacked ? 2 * flaps.h + flaps.gap : flaps.h;
  const int group_w = flaps_w + (f.ampm_w ? ui::px(6) + f.ampm_w : 0);
  const lv_font_t *bold = w.title_font ? w.title_font : w.value_font;
  int bold_top, bold_h;
  digit_box(bold, bold_top, bold_h);
  const std::string weekday = weekday_text(f.now), date = day_month(f.now);
  const int date_w = std::max(text_width(weekday, bold), text_width(date, f.small)),
            date_h = bold_h + line_gap + f.small_h;
  int x, y;
  if (!stacked && group_w - reach + gap + date_w <= f.width && date_h <= f.height) {
    const int spare = std::min(std::max(0, f.width + reach - (group_w + gap + date_w)) / 2, gap);
    x = spare - reach;
    y = (f.height - flaps.h) / 2;
    const int date_x = x + group_w + gap + spare, date_y = (f.height - date_h) / 2;
    digit_label(w, clock_part::TIME, bold, date_x, date_y, date_w + 2, LV_TEXT_ALIGN_LEFT, weekday);
    digit_label(w, clock_part::DATE, f.small, date_x, date_y + bold_h + line_gap, date_w + 2, LV_TEXT_ALIGN_LEFT, date);
    set_hidden(w.parts[clock_part::TIME], false);
    set_hidden(w.parts[clock_part::DATE], false);
  } else {
    const bool under = stacked && flaps_h + gap + f.small_h <= f.height && text_width(date, f.small) <= f.width;
    x = (f.width - group_w) / 2;
    y = (f.height - (flaps_h + (under ? gap + f.small_h : 0))) / 2;
    if (under) {
      digit_label(w, clock_part::DATE, f.small, 0, y + flaps_h + gap, f.width, LV_TEXT_ALIGN_CENTER, date);
      set_hidden(w.parts[clock_part::DATE], false);
    } else show_part(w, clock_part::DATE, false);
    show_part(w, clock_part::TIME, false);
  }
  for (unsigned i = 0; i < 2; ++i)
    flap(f, flaps, i, stacked ? x : x + i * (flaps.w + flaps.gap), stacked ? y + i * (flaps.h + flaps.gap) : y,
         std::max(ui::px(4), flaps.h / 9), std::max(1, flaps.h / 45));
  // AM/PM beside the minutes on the digits' baseline; beside the hours when the flaps are stacked.
  digit_label(w, clock_part::FLIP_AM_PM, f.small, x + flaps_w + ui::px(6),
              y + (flaps.h - flaps.digits_h) / 2 + flaps.digits_h - f.small_h, std::max(1, f.ampm_w),
              LV_TEXT_ALIGN_LEFT, f.ampm);
  set_hidden(w.parts[clock_part::FLIP_AM_PM], f.ampm.empty());
  show_part(w, clock_part::AM_PM, false);
}

static void render_flip(Widgets &w, const Tile &t, int width, int height) {
  begin_extra(w, Drawn::FLIP, width, height);
  const Flip f = flip_of(w, width, height);
  if (w.full || (w.wide && t.row_span() >= 2)) flip_large(f);
  else flip_small(f, t);
}

#ifdef SD_MOD_CLOCK_FACES
// ---- The clock library

// A face of the clock library (module clock_faces, firmware 0.60.0+; docs/CLOCK_FACES.md), the one the screensaver
// shares: it is drawn whole every minute into one object over the whole card, its padding and its rounded corner
// included, in the card's own tones. Part 0 is that object; the library cleans and fills it.
static bool render_library(Widgets &w, const Tile &t, int width, int height) {
  const auto face = clock_faces::face_of(t.display.empty() ? std::string("digital") : t.display);
  if (face == clock_faces::NONE) return false;
  begin_extra(w, Drawn::LIBRARY, width, height);
  const int pad = lv_obj_get_style_space_left(w.tile, LV_PART_MAIN),
            top = lv_obj_get_style_space_top(w.tile, LV_PART_MAIN);
  const int border = lv_obj_get_style_border_width(w.tile, LV_PART_MAIN);
  const int W = lv_obj_get_width(w.tile) - 2 * border, H = lv_obj_get_height(w.tile) - 2 * border;
  auto *&stage = w.parts[0];
  if (!stage) stage = kit::room(w.extra);
  lv_obj_clean(stage);
  const int radius = std::max(0, (int) lv_obj_get_style_radius(w.tile, LV_PART_MAIN) - border);
  // `pad` and `top` are LVGL's space, the border with the padding: the room begins inside the border, as W and H say.
  // In a page's widget column there is no card, and the room is the column's (tile_faces_lvgl.h, in_column).
  const bool bare = w.spot != 0;
  // The rim's ticks and the fan's field run to the edges of their card; without one they are a round dial, at the left
  // edge as all words of the column.
  const bool round = bare && (face == clock_faces::FAN || face == clock_faces::RIM);
  const int wide = round ? std::min(width, height) : width, high = round ? wide : height;
  if (bare) kit::place(stage, {0, (height - high) / 2, wide, high});
  else kit::place(stage, {border - pad, border - top, W, H});
  // A face keeps to the card's rounded corners itself (Room::radius), but Pride, which fills the card to its edges with
  // its stripes and chevron: only its corners are clipped, a layer as large as the card once a minute, and only on the
  // boards with this module, which all have PSRAM (tests/test_layer_free.py names it).
  lv_obj_set_style_radius(stage, radius, 0);
  lv_obj_set_style_clip_corner(stage, face == clock_faces::PRIDE, 0);
  lv_obj_set_style_bg_opa(stage, LV_OPA_TRANSP, 0);
  const lv_color_t bg = lv_obj_get_style_bg_color(w.tile, LV_PART_MAIN);
  const uint32_t ground = lv_obj_get_style_bg_opa(w.tile, LV_PART_MAIN) == LV_OPA_TRANSP
                              ? card_ground(w)
                              : (uint32_t) bg.red << 16 | (uint32_t) bg.green << 8 | bg.blue;
  clock_faces::Tones k;
  k.ground = ground;
  k.ink = theme::hex(theme::INK);
  k.soft = theme::hex(theme::MUTED);
  k.tick = theme::soft(k.ink, ground, 235);
  k.minor = theme::soft(k.ink, ground, 95);
  k.hand = k.ink;
  k.edge = ground;
  k.accent = theme::foreground(theme::ha::ORANGE);
  k.track = theme::hex(theme::TRACK);
  k.rail = theme::rail(k.track, ground);
  k.dark = theme::dark;
  const auto room = bare ? clock_faces::Room{wide, high, 0, round ? wide / 2 : 0}
                         : clock_faces::Room{W, H, std::max(pad, top), radius};
  clock_faces::draw_face(stage, face, room, k, now(), clock_faces::SunTimes{t.extra().sunrise, t.extra().sunset},
                         t.clock_seconds);
  return true;
}
#endif

// ---- The colours, from the card's palette (called where the other cards get theirs)

// The colours of a dial with its date and of the digits: the numerals, the hands and the words in the card's ink, the
// marks and the lesser words muted.
void paint_dial(Widgets &w, lv_color_t ink, lv_color_t muted, lv_color_t hand) {
  const auto lesser = [&](unsigned i) {
    if (w.drawn == Drawn::ANALOG_DATE)
      return i == clock_part::WEEKDAY || i == clock_part::MONTH;  // the weekday over the day and the month beside it
    return i == clock_part::DATE ||
           (i == clock_part::AM_PM && w.drawn == Drawn::DIGITAL);  // the date, and AM or PM after the digits
  };
  for (unsigned i = 0; i < w.parts.size(); ++i) {
    auto *p = w.parts[i];
    if (!p) continue;
    if (lv_obj_check_type(p, &lv_label_class)) set_color(p, LV_STYLE_TEXT_COLOR, lesser(i) ? muted : ink);
    else if (lv_obj_check_type(p, &lv_line_class))
      set_color(p, LV_STYLE_LINE_COLOR,
                i == clock_part::SECOND_HAND   ? lv_color_hex(theme::foreground(theme::ha::ALARM))
                : i == clock_part::MINUTE_HAND ? hand
                : i < clock_part::MARKS        ? muted
                                               : ink);
    else set_color(p, LV_STYLE_BG_COLOR, i == clock_part::CENTRE ? hand : muted);
  }
}

// The colours of the calm dial and the flip clock.
void paint_face(Widgets &w, lv_color_t ink, lv_color_t muted, lv_color_t accent) {
  const bool flip = w.drawn == Drawn::FLIP;
  const lv_color_t block = theme::color(theme::TRACK);
  const lv_color_t card = lv_obj_get_style_bg_opa(w.tile, LV_PART_MAIN) == LV_OPA_TRANSP
                              ? lv_color_hex(card_ground(w))
                              : lv_obj_get_style_bg_color(w.tile, LV_PART_MAIN);
  for (unsigned i = 0; i < w.parts.size(); ++i) {
    auto *p = w.parts[i];
    if (!p) continue;
    if (lv_obj_check_type(p, &lv_label_class)) {
      set_color(p, LV_STYLE_TEXT_COLOR,
                (flip ? (i == clock_part::FLIP_AM_PM || i == clock_part::DATE)
                      : (i == clock_part::DATE || i == clock_part::AM_PM))
                    ? muted
                    : ink);
      continue;
    }
    if (flip) {
      const bool seam = i == clock_part::FLIP_SEAMS || i == clock_part::FLIP_SEAMS + 1;
      // The two flaps are a shape by their colour on a lit glass and by their rim on one of ink (theme::rim).
      set_color(p, LV_STYLE_BG_COLOR, seam ? card : block);
      if (!seam) theme::rim(p, true);
      continue;
    }
    // The calm dial is the card turned round: a disc in the ink's colour, its strokes and hour hand in the card's
    // (dark on a light card, light on a dark one), so it stands out instead of fading into the card.
    if (lv_obj_check_type(p, &lv_line_class))
      set_color(p, LV_STYLE_LINE_COLOR,
                i == clock_part::SECOND_HAND   ? lv_color_hex(theme::foreground(theme::ha::ALARM))
                : i == clock_part::MINUTE_HAND ? accent
                                               : card);
    else set_color(p, LV_STYLE_BG_COLOR, i == clock_part::DISC ? ink : i == clock_part::CENTRE ? accent : muted);
  }
}

// ---- The face a tile asks for

void render_clock(Widgets &w, const Tile &t, int width, int height) {
#ifdef SD_MOD_CLOCK_FACES
  if (render_library(w, t, width, height)) return;
#endif
  if (t.display == "analog") return render_dial(w, width, height);
  const bool calm = t.display == "dial";
  if (!calm && t.display != "flip") return render_digits(w, t, width, height);
  // A part made on this render has no colour yet: the palette pass paints it (it runs after this, on a change).
  const auto made = [&w] {
    return std::count_if(w.parts.begin(), w.parts.end(), [](lv_obj_t *p) { return p != nullptr; });
  };
  const auto before = w.drawn == (calm ? Drawn::CALM : Drawn::FLIP) ? made() : -1;
  if (calm) render_calm_dial(w, t, width, height);
  else render_flip(w, t, width, height);
  if (made() != before) w.paint_again();
}

}  // namespace runtime_tiles
