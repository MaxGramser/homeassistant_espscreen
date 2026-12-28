// The history card: numbers as a line with axes, states as a timeline.
//
// The part of the tile renderer that draws this with LVGL. It belongs to runtime_tiles.h's translation unit: it is
// included there in its place and uses what stands before it there (the model, the widgets, the cards' shared
// helpers). ESPHome also includes every header of a component on its own (esphome.h): there this file is empty,
// which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: the rules themselves, which are plain C++ without LVGL in history_view.h.
// What proves it: tests/test_history_view.cpp, tests/test_history_card.py.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
// ---- History card (firmware 0.2.51+): numbers as a line with axes, states as a timeline ----
// Sensors, numbers, switches, binary sensors and people. The card asks the manager for the chosen range when it
// opens (an hour, a day or a week; always 24 averages or 96 slots) and draws what comes back. A finger on the
// graph shows the value or state and its time at the top, until it lifts.
inline bool history_card(const Tile &t) {
  auto d = t.domain();
  return d == Domain::SENSOR || d == Domain::BINARY_SENSOR || d == Domain::SWITCH || d == Domain::INPUT_BOOLEAN ||
         d == Domain::PERSON || d == Domain::NUMBER || d == Domain::INPUT_NUMBER;
}

// Before the history arrives: a line for numbers, a timeline for the rest.
inline bool history_line_guess(const Tile &t) {
  auto d = t.domain();
  if (d == Domain::NUMBER || d == Domain::INPUT_NUMBER) return true;
  if (d != Domain::SENSOR || t.device_class == "enum" || t.device_class == "timestamp" || t.device_class == "date")
    return false;
  if (!t.unit.empty()) return true;
  char *end = nullptr;
  std::strtof(t.state.c_str(), &end);
  return end != t.state.c_str();
}

// The open card's parts that a finger changes, and the plot: x, y, w, h on the screen.
struct HistoryChart {
  lv_obj_t *value = nullptr, *first = nullptr, *second = nullptr, *area = nullptr, *status = nullptr;
  int x = 0, y = 0, w = 0, h = 0;
  int head_x = 0, head_w = 0, head_y = 0;  // the room the value and the lines beside it share, and its middle line
  float bottom = 0, top = 1;
  // The highest and lowest moment the card shows: the history's, or the value now when it goes beyond them.
  float high = NAN, low = NAN;
  uint32_t high_at = 0, low_at = 0;
  bool line = true, ready = false;
  uint32_t accent = theme::ha::BLUE;
  std::string value_text, first_text, second_text;
  lv_point_precise_t *points = nullptr;
  unsigned count = 0;
};

SD_GLOBAL HistoryChart history_chart;
inline lv_obj_t *history_switch = nullptr;  // the card's switch, for what can be switched
inline void history_forget() {
  history_switch = nullptr;
  auto &c = history_chart;
  c.value = c.first = c.second = c.area = c.status = nullptr;
  c.count = 0;
  c.ready = false;
  c.high = c.low = NAN;
}

inline float history_y(float value) {
  const auto &c = history_chart;
  return c.y + c.h - (std::clamp(value, c.bottom, c.top) - c.bottom) / (c.top - c.bottom) * c.h;
}

// Where a moment of the range lies across the plot, from its left edge.
inline float history_x(uint32_t at) {
  const auto &h = history;
  const auto &c = history_chart;
  return float(std::clamp(at, h.start, h.end) - h.start) / float(std::max<uint32_t>(1, h.end - h.start)) * (c.w - 1);
}

// The history holds the open card's entity and range, and is new: the answer to this opening, or less than a
// minute old (a card opened again shows it at once while it asks).
inline bool history_fits(const Tile &t) {
  return history.entity == t.entity && history.hours == history_hours &&
         (history_answered || esphome::millis() - history_received_at < 60000);
}

// Home Assistant's word for the state now: from this entity's history words, else the card's own. The history can
// still be the previous card's while this one waits for its answer.
inline std::string history_words(const Tile &t) {
  if (!t.available()) return tr(txt::ha_unavailable);
  if (history.entity == t.entity)
    for (const auto &pair : history.words)
      if (pair.first == t.state) return pair.second;
  return detail_state(t);
}

inline std::string history_clock(uint32_t epoch, bool weekday) {
  return history_view::clock(epoch, history.offset, screen_settings::current.clock_24h != 0, weekday);
}

// The soft area under the line, down to the plot's bottom in one even tone over the card (theme::area_under), no
// layer buffer.
inline void history_fill(lv_event_t *e) {
  const auto &c = history_chart;
  if (!c.line || c.count < 2 || !c.area) return;
  auto *layer = lv_event_get_layer(e);
  lv_area_t area;
  lv_obj_get_coords(c.area, &area);
  const theme::Dress under = theme::area(c.accent);
  const lv_value_precise_t ox = area.x1, oy = area.y1, base = area.y2 + 1;
  // The colour under the plot: the nearest that covers (ground_under, which media_card_lvgl.h declares after this).
  lv_color_t ground = theme::color(theme::CARD);
  for (auto *o = lv_obj_get_parent(c.area); o; o = lv_obj_get_parent(o))
    if (lv_obj_get_style_bg_opa(o, LV_PART_MAIN) >= LV_OPA_MAX) {
      ground = lv_obj_get_style_bg_color(o, LV_PART_MAIN);
      break;
    }
  for (unsigned i = 0; i + 1 < c.count; ++i) {
    const auto &a = c.points[i], &b = c.points[i + 1];
    theme::area_under(layer, lv_color_hex(under.ground), under.opa, ground, ox + a.x, oy + a.y, ox + b.x, oy + b.y,
                      base);
  }
}

// The timeline: one rectangle per run, drawn in the bar's own draw event instead of an object each.
inline void history_bar(lv_event_t *e) {
  const auto &h = history;
  if (h.line || !h.slots) return;
  auto *obj = lv_event_get_current_target_obj(e);
  auto *layer = lv_event_get_layer(e);
  lv_area_t area;
  lv_obj_get_coords(obj, &area);
  const int w = lv_area_get_width(&area);
  lv_draw_rect_dsc_t dsc;
  lv_draw_rect_dsc_init(&dsc);
  dsc.bg_opa = LV_OPA_COVER;
  for (size_t i = 0; i < h.runs.size(); ++i) {
    const int state = h.runs[i].state;
    const int x1 = area.x1 + w * h.runs[i].slot / h.slots,
              x2 = area.x1 + w * history_view::run_end(h.runs, h.slots, i) / h.slots - 1;
    dsc.bg_color =
        lv_color_hex(state < 0 || state >= static_cast<int>(h.states.size()) ? theme::hex(theme::TRACK)
                                                                             : theme::state(h.states[state].color));
    lv_area_t piece{x1, area.y1, std::max(x1, x2), area.y2};
    lv_draw_rect(layer, &dsc, &piece);
  }
}

// The value's own font: the large digits where the board has them.
inline const lv_font_t *history_value_font() {
  return watch_value_font ? watch_value_font : (watch_font ? watch_font : detail_font);
}

// The head of the card: the value at the left and the two lines about it at the right share one room, by what they say
// now. Asked again whenever a finger changes them; the value stands against the left edge and the lines against the
// right one, so neither moves. A fixed column for the widest word a finger could bring ("No data", in the value's large
// digits) left "On · 44 min" beside "Off" a few letters, with half the glass empty between them (2026-12-14).
inline void history_head() {
  auto &c = history_chart;
  if (!c.value || !c.first || !c.second) return;
  auto wide = [](lv_obj_t *o, const lv_font_t *font) { return text_width(lv_label_get_text(o), font) + 2; };
  const lv_font_t *text = control_font ? control_font : detail_font, *small = small_font ? small_font : text;
  const lv_font_t *big = history_value_font(),
                  *middle = watch_font && line_of(watch_font) < line_of(big) ? watch_font : big;
  // The largest letters in which both stand whole; the lines give way before the value does. Where nothing fits, the
  // value keeps the larger half and both end in dots.
  const std::pair<const lv_font_t *, const lv_font_t *> steps[] = {
      {big, text}, {big, small}, {middle, text}, {middle, small}, {detail_font, small}};
  const int gap = ui::px(ui::large() ? 12 : 6);
  const lv_font_t *value = detail_font, *lines = small;
  int value_w = std::min(wide(c.value, detail_font), c.head_w * 11 / 20);
  for (const auto &[v, l] : steps) {
    const int w = wide(c.value, v);
    if (w + gap + std::max(wide(c.first, l), wide(c.second, l)) > c.head_w) continue;
    value = v;
    lines = l;
    value_w = w;
    break;
  }
  const int words_w = std::max(20, c.head_w - gap - value_w), line_h = line_of(lines);
  auto place = [](lv_obj_t *o, const lv_font_t *font, int x, int y, int w) {
    set_font(o, font);
    set_number(o, LV_STYLE_X, x);
    set_number(o, LV_STYLE_Y, y);
    set_number(o, LV_STYLE_WIDTH, w);
    set_number(o, LV_STYLE_HEIGHT, line_of(font));
  };
  place(c.value, value, c.head_x, c.head_y - line_of(value) / 2, value_w);
  place(c.first, lines, c.head_x + c.head_w - words_w, c.head_y - line_h, words_w);
  place(c.second, lines, c.head_x + c.head_w - words_w, c.head_y, words_w);
}

inline void history_restore() {
  auto &c = history_chart;
  if (c.value) {
    label(c.value, c.value_text);
    lv_obj_set_style_text_color(c.value, theme::color(theme::INK), 0);
  }
  if (c.first) label(c.first, c.first_text);
  if (c.second) label(c.second, c.second_text);
  history_head();
}

// A finger on the graph: the value (or state) of the moment under it, and when, at the top of the card. The graph
// itself stays as it is.
inline void history_scrub(lv_event_t *e) {
  auto &c = history_chart;
  const auto &h = history;
  auto code = lv_event_get_code(e);
  if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
    history_restore();
    return;
  }
  if ((code != LV_EVENT_PRESSED && code != LV_EVENT_PRESSING) || !c.ready || !c.value || !lv_indev_active()) return;
  lv_point_t point;
  lv_indev_get_point(lv_indev_active(), &point);
  // A finger's point is the screen's; the plot's own x is the card's, and a card that does not fill the
  // glass stands in the middle of it. Reading the two against each other put the whole graph a card's
  // left edge too far left: on a ten-inch screen the middle of the glass already read "now" and the
  // card's own left half read the start of the range (firmware 0.2.82).
  const float fraction = std::clamp(float(point.x - detail_screen_x(c.x)) / float(std::max(1, c.w)), 0.0f, 1.0f);
  const bool week = h.hours == 168;
  if (c.line) {
    // A part without a value (before the sensor existed, while it was unavailable) says so.
    const int i = history_view::part_at(fraction);
    const uint64_t span = h.end - h.start;
    const uint32_t begin = h.start + static_cast<uint32_t>(span * i / history_view::PARTS),
                   finish = h.start + static_cast<uint32_t>(span * (i + 1) / history_view::PARTS);
    label(c.value,
          h.has[i] ? history_view::number(h.values[i], h.decimals, h.unit) : std::string(tr(txt::history_no_data)));
    lv_obj_set_style_text_color(c.value,
                                lv_color_hex(h.has[i] ? theme::foreground(c.accent) : theme::hex(theme::SUBTLE)), 0);
    if (c.first) label(c.first, history_clock(begin, week) + " \u2013 " + history_clock(finish, false));
    if (c.second)
      label(c.second, !h.has[i] ? std::string()
                      : h.hours == 1
                          ? std::string(tr(txt::history_average))
                          : fill(txt::history_average_of, "duration", history_view::duration(finish - begin)));
  } else {
    // A run reads the real times of its state, not the slots it covers: a door open for 5 minutes says 5 min.
    const int r = history_view::run_at(h.runs, h.slots, fraction);
    if (r < 0) return;
    const auto &run = h.runs[r];
    const uint32_t begin = h.start + run.begin, finish = h.start + run.end;
    label(c.value, run.state < 0 || run.state >= static_cast<int>(h.states.size())
                       ? std::string(tr(txt::history_no_data))
                       : h.states[run.state].label);
    if (c.first)
      label(c.first, history_clock(begin, week) + " \u2013 " + history_clock(finish, week && finish - begin >= 43200));
    if (c.second) label(c.second, history_view::duration(run.seconds));
  }
  history_head();
}

// The transparent area a finger scrubs, over the graph and a little around it; it keeps the finger while it drags.
inline void history_touch(int x, int y, int w, int h) {
  auto *area = kit::room(detail_root, {x, y, w, h});
  lv_obj_add_flag(area, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_flag(area, LV_OBJ_FLAG_PRESS_LOCK);
  lv_obj_remove_flag(area, LV_OBJ_FLAG_GESTURE_BUBBLE);
  lv_obj_add_event_cb(area, history_scrub, LV_EVENT_ALL, nullptr);
}

// Times below the graph: round clock times (weekdays for a week) where they fit, and "Now" at the end.
inline void history_times(int x, int w, int y, const lv_font_t *font, bool large) {
  const auto &h = history;
  const lv_font_t *bold = detail_font ? detail_font : font;
  const int now_w = text_width(tr(txt::history_now), bold), gap = ui::px(large ? 10 : 6);
  kit::words(detail_root, tr(txt::history_now), {.x = x + w - now_w, .y = y, .w = now_w + 2, .font = bold});
  int last = x - 1000;
  for (uint32_t at : h.times) {
    if (at <= h.start || at >= h.end) continue;
    const std::string words = h.hours == 168
                                  ? history_view::clock(at, h.offset, true, true).substr(0, 3)
                                  : history_view::axis_clock(at, h.offset, screen_settings::current.clock_24h != 0);
    const int tw = text_width(words, font),
              cx = x + static_cast<int>(std::lround(float(at - h.start) / float(h.end - h.start) * w));
    const int left = std::max(x - (ui::px(large ? 8 : 4)), cx - tw / 2);
    if (left <= last + gap || left + tw > x + w - now_w - gap) continue;
    kit::box(detail_root, {{cx, y - (ui::px(large ? 7 : 4)), 1, ui::px(large ? 5 : 3)}, theme::TICK});
    kit::words(detail_root, words, {.x = left, .y = y, .w = tw + 2, .font = font, .ink = theme::SUBTLE});
    last = left + tw;
  }
}

// The value now can lie outside the history (the last hour is not in the statistics yet): the plot makes room.
inline void history_scale(float current) {
  auto &c = history_chart;
  c.bottom = history.bottom;
  c.top = history.top;
  if (!std::isfinite(current) || (current >= c.bottom && current <= c.top)) return;
  const float margin = (std::max(c.top, current) - std::min(c.bottom, current)) * 0.06f;
  if (current < c.bottom) c.bottom = current - margin;
  else c.top = current + margin;
}

// The value's lines across the plot, with their numbers at its left. False where the card has no room for a plot.
inline bool history_axis(bool large, const kit::Rect &card, const lv_font_t *small) {
  auto &c = history_chart;
  const int label_h = lv_font_get_line_height(small), edge = ui::px(large ? 14 : 8);
  int label_w = 0;
  for (const auto &tick : history.ticks) label_w = std::max(label_w, text_width(tick.second, small));
  c.x = card.x + edge + label_w + (label_w ? ui::px(large ? 10 : 5) : 0);
  c.w = card.right() - ui::px(large ? 18 : 10) - c.x;
  c.y = card.y + ui::px(large ? 22 : 10);
  c.h = card.bottom() - (label_h + ui::px(large ? 16 : 8)) - c.y;
  if (c.w < 40 || c.h < 24) return false;
  for (const auto &tick : history.ticks) {
    const int ty = static_cast<int>(std::lround(history_y(tick.first)));
    kit::box(detail_root, {{c.x, ty, c.w, 1}, theme::GRID});
    kit::words(detail_root, tick.second,
               {.x = card.x + edge,
                .y = ty - label_h / 2,
                .w = label_w + 2,
                .font = small,
                .ink = theme::SUBTLE,
                .align = LV_TEXT_ALIGN_RIGHT});
  }
  return true;
}

// Where the rings of the highest and the lowest moment stand across the plot.
struct HistoryPeaks {
  float high_x, low_x;
};

// The curve: through the middle of each part, from the left edge when the range begins with a value, to "Now" at the
// right (the value now); one that never overshoots them, so the axis and the highest and lowest moment stay true. The
// averages only reach the highest and lowest moment in their hour, so the line also runs through those two moments: its
// peak and its valley are where the rings are.
inline HistoryPeaks history_curve(bool large, float current) {
  using namespace history_view;
  auto &c = history_chart;
  const auto &h = history;
  float xs[PARTS + 4], ys[PARTS + 4];
  unsigned n = 0;
  auto point = [&](float x, float value) {
    xs[n] = x;
    ys[n++] = history_y(value) - c.y;
  };
  for (int i = 0; i < PARTS; ++i) {
    if (!h.has[i]) continue;
    if (i == 0) point(0, h.values[i]);
    point(part_middle(i) * (c.w - 1), h.values[i]);
  }
  if (n && std::isfinite(current)) point(float(c.w - 1), current);
  // A moment takes the place of its part's point, so the curve stays smooth; its ring goes where the point is.
  HistoryPeaks peaks{history_x(c.high_at), history_x(c.low_at)};
  if (n) {
    const float snap = (c.w - 1) / float(2 * PARTS);
    int kept = -1;
    if (std::isfinite(c.high) &&
        (kept = through(xs, ys, n, PARTS + 4, peaks.high_x, history_y(c.high) - c.y, snap)) >= 0)
      peaks.high_x = xs[kept];
    if (std::isfinite(c.low)) {
      const int at = through(xs, ys, n, PARTS + 4, peaks.low_x, history_y(c.low) - c.y, snap, kept);
      if (at >= 0) peaks.low_x = xs[at];
    }
  }
  if (!c.points) c.points = new_points();
  const int steps = curve_steps((c.w - 1) / float(PARTS), ui::px(large ? 7 : 5));
  c.count = n >= 2 ? monotone(xs, ys, n, steps, c.points, POINT_BUFFER) : 0;
  return peaks;
}

inline void history_stroke(bool large) {
  auto &c = history_chart;
  c.area = kit::room(detail_root, {c.x, c.y, c.w, c.h});
  lv_obj_add_event_cb(c.area, history_fill, LV_EVENT_DRAW_MAIN, nullptr);
  if (c.count < 2) return;
  auto *stroke = lv_line_create(detail_root);
  lv_obj_remove_flag(stroke, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_line_rounded(stroke, true, 0);
  lv_obj_set_style_line_width(stroke, ui::px(large ? 3 : 2), 0);
  lv_obj_set_style_line_color(stroke, lv_color_hex(c.accent), 0);
  lv_line_set_points(stroke, c.points, c.count);
  lv_obj_set_pos(stroke, c.x, c.y);
}

// A disc on the line at `x` across the plot, `size` wide.
inline kit::Rect history_dot(float value, float x, int size) {
  const auto &c = history_chart;
  return {c.x + static_cast<int>(std::lround(x)) - size / 2, static_cast<int>(std::lround(history_y(value))) - size / 2,
          size, size};
}

// The highest or the lowest moment as a ring; the larger glasses write its value beside it.
inline void history_ring(bool large, int card_y, float value, float x, bool high) {
  const auto &c = history_chart;
  const auto at = history_dot(value, x, ui::px(large ? 12 : 8));
  auto *o = kit::box(detail_root, {at, theme::CARD, at.w / 2});
  lv_obj_set_style_border_width(o, ui::px(large ? 3 : 2), 0);
  lv_obj_set_style_border_color(o, lv_color_hex(c.accent), 0);
  if (!large) return;
  const std::string words = history_view::number(value, history.decimals, "");
  const int lh = lv_font_get_line_height(detail_font), tw = text_width(words, detail_font) + 2;
  const int above = at.y - lh - 2, below = at.cy() + at.h / 2 + 2;
  int y = high ? above : below;
  if (y < card_y + 4) y = below;
  if (y + lh > c.y + c.h + 6) y = above;
  const int left = std::max(c.x, std::min(at.cx() - tw / 2, c.x + c.w - tw));
  kit::words(detail_root, words, {.x = left, .y = y, .w = tw, .font = detail_font, .align = LV_TEXT_ALIGN_CENTER});
}

inline void render_history_line(bool large, const kit::Rect &card, const lv_font_t *small, float current) {
  auto &c = history_chart;
  history_scale(current);
  if (!history_axis(large, card, small)) return;
  const auto peaks = history_curve(large, current);
  history_stroke(large);
  if (std::isfinite(c.high)) history_ring(large, card.y, c.high, peaks.high_x, true);
  if (std::isfinite(c.low) && c.low != c.high) history_ring(large, card.y, c.low, peaks.low_x, false);
  if (std::isfinite(current)) {
    const auto at = history_dot(current, float(c.w - 1), ui::px(large ? 12 : 8));
    auto *o = kit::box(detail_root, {at, c.accent, at.w / 2});
    lv_obj_set_style_border_width(o, 2, 0);
    lv_obj_set_style_border_color(o, theme::color(theme::CARD), 0);
  }
  history_times(c.x, c.w, c.y + c.h + ui::px(large ? 8 : 4), small, large);
  history_touch(c.x - ui::px(large ? 14 : 8), card.y, c.w + ui::px(large ? 28 : 16), card.h);
}

inline void render_history_timeline(bool large, const kit::Rect &card, const lv_font_t *small) {
  auto &c = history_chart;
  const auto &h = history;
  const int edge = ui::px(large ? 16 : 8), label_h = lv_font_get_line_height(small), times_gap = ui::px(large ? 8 : 4),
            legend_gap = ui::px(large ? 16 : 6);
  const int row_h = label_h + ui::px(large ? 10 : 3), square = ui::px(large ? 14 : 8);
  c.x = card.x + edge;
  c.w = card.w - 2 * edge;
  // The bar gives way on a low card, so the times and one row of the legend stand on the card too.
  c.h = std::clamp(card.h - 2 * edge - times_gap - 2 * label_h - legend_gap, ui::px(large ? 20 : 12),
                   ui::px(large ? 56 : 24));
  // Bar, times and legend as one block in the middle of the card; a legend that does not fit loses its last rows.
  const int above = c.h + times_gap + label_h + legend_gap;
  const auto list = overlay_card::reach(card.w, c.w);
  const int words_at = square + ui::px(large ? 10 : 5), after = ui::px(large ? 14 : 8);
  // Two columns, or one where a state and its time do not fit beside each other in half the room and the card has the
  // height for a row each (a standing glass of e-paper wrote "O 12 h 28 min" for Off).
  int need = 0;
  for (const auto &s : h.states)
    need = std::max(need, words_at + text_width(s.label, small) + 8 +
                              text_width(history_view::duration(s.seconds), small) + 2 + after);
  const int fits = std::max(1, (card.h - 2 * edge - above + row_h - label_h) / row_h),
            columns = need > list.w / 2 && static_cast<int>(h.states.size()) <= fits ? 1 : 2;
  const int rows = std::max(1, std::min(static_cast<int>((h.states.size() + columns - 1) / columns), fits));
  const int block = above + rows * row_h - (row_h - label_h);
  c.y = card.y + std::max(edge, (card.h - block) / 2);
  auto *bar = kit::room(detail_root, {c.x, c.y, c.w, c.h});
  lv_obj_add_event_cb(bar, history_bar, LV_EVENT_DRAW_MAIN, nullptr);
  history_times(c.x, c.w, c.y + c.h + times_gap, small, large);
  // Every state with its colour and its time. The bar is the graph and takes the glass; the
  // legend is read, so it keeps a hand's width in the middle, where a time at the far edge would be lost.
  const int top = c.y + above, col_w = list.w / columns, list_x = card.x + list.x;
  const size_t shown = std::min<size_t>(h.states.size(), static_cast<size_t>(rows) * columns);
  for (size_t i = 0; i < shown; ++i) {
    const int lx = list_x + static_cast<int>(i % columns) * col_w, ly = top + static_cast<int>(i / columns) * row_h;
    kit::box(
        detail_root,
        {{lx, ly + (label_h - square) / 2, square, square}, theme::state(h.states[i].color), ui::px(large ? 4 : 2)});
    const std::string time = history_view::duration(h.states[i].seconds);
    const int tw = text_width(time, small) + 2, words_x = lx + words_at, time_x = lx + col_w - after - tw;
    kit::words(detail_root, h.states[i].label,
               {.x = words_x, .y = ly, .w = std::max(8, time_x - words_x - 6), .font = small});
    kit::words(detail_root, time, {.x = time_x, .y = ly, .w = tw, .font = small, .ink = theme::SUBTLE});
  }
  history_touch(c.x - ui::px(large ? 14 : 8), card.y, c.w + ui::px(large ? 28 : 16),
                c.y + c.h + ui::px(large ? 24 : 12) - card.y);
}

// The range: an hour, a day or a week, as one segmented row. It asks the manager, not Home Assistant, so
// waiting for a command does not lock it. However thin the row is drawn, each key keeps a finger's worth
// of touch area (overlay_card::touchable), as the other segmented rows do, and the strip under the row down to the
// glass's edge (reach_down, `bottom`).
inline constexpr uint32_t HISTORY_RANGES[] = {1, 24, 168};  // in hours
inline void history_range(Tile &, int i) {
  if (history_hours == HISTORY_RANGES[i]) return;
  history_hours = HISTORY_RANGES[i];
  show_card_again();
}

inline void history_ranges(int x, int y, int w, int h, int bottom) {
  const int chosen = (int) (std::find(std::begin(HISTORY_RANGES), std::end(HISTORY_RANGES), history_hours) -
                            std::begin(HISTORY_RANGES));
  const auto made =
      card_segments({.at = {x, y, w, h},
                     .labels = {tr(txt::history_range_hour), tr(txt::history_range_day), tr(txt::history_range_week)},
                     .chosen = chosen,
                     .font = control_font ? control_font : detail_font,
                     .track = theme::CARD,
                     .line = theme::LINE,
                     .even = true},
                    {history_range, 0, When::LOCAL, false});
  for (auto *segment : made) reach_down(segment, bottom);
}

// A card that opens starts on a day, or on an hour for a tile whose graph shows hours; switching ranges keeps it open.
inline void history_start(const Tile &t) {
  history_hours = t.history_hours == 1 ? 1 : 24;
  history_asked_entity.clear();
}

// The history the card waits for: drawn once it is here (a finger on the screen holds that back), asked for again every
// 30 s, and after 8 s without it (an app from before 0.2.59, Home Assistant away) the card says so.
inline void history_tick(Tile &t) {
  if (history_chart.status && !history_chart.ready) {
    const uint32_t now = esphome::millis();
    if (history_fits(t)) refresh_detail(detail_index);
    else if (now - history_asked_at > 30000) history_request(t.entity, history_hours);
    else if (now - history_asked_at > 8000) label(history_chart.status, tr(txt::history_unavailable));
  }
  if (history_switch && !lv_obj_has_state(history_switch, LV_STATE_PRESSED)) {
    if (t.state == "on") lv_obj_add_state(history_switch, LV_STATE_CHECKED);
    else lv_obj_remove_state(history_switch, LV_STATE_CHECKED);
  }
}

// ---- The card: the value and what the history says about it, a number's slider, the graph, and the ranges under it

inline const lv_font_t *history_text_font() { return control_font ? control_font : detail_font; }

// The value of a tile whose state is a number, else NAN.
inline float history_number(const Tile &t) {
  char *end = nullptr;
  const float value = std::strtof(t.state.c_str(), &end);
  return end != t.state.c_str() && std::isfinite(value) && t.available() ? value : NAN;
}

// The words over a line: the value now, in Home Assistant's own words where it has them (a duration in hours and
// minutes, firmware 0.56.0+), and the highest and the lowest moment with their times.
inline void history_line_words(const Tile &t, float current) {
  auto &c = history_chart;
  const auto &h = history;
  int decimals = 0;
  const auto dot = t.state.find('.');
  if (c.ready) decimals = h.decimals;
  else if (dot != std::string::npos) decimals = (int) std::min<size_t>(4, t.state.size() - dot - 1);
  if (!t.available()) c.value_text = tr(txt::ha_unavailable);
  else if (!std::isfinite(current)) c.value_text = t.state;
  else if (!t.extra().state_word.empty()) c.value_text = t.extra().state_word;
  else c.value_text = history_view::number(current, decimals, t.unit);
  if (c.ready) {
    if (h.has_high) {
      c.high = h.high;
      c.high_at = h.high_at;
    }
    if (h.has_low) {
      c.low = h.low;
      c.low_at = h.low_at;
    }
    // The value now counts too: it can lie beyond the history (the running hour is not in the statistics yet).
    if (std::isfinite(current) && std::isfinite(c.high) && current > c.high) {
      c.high = current;
      c.high_at = h.end;
    }
    if (std::isfinite(current) && std::isfinite(c.low) && current < c.low) {
      c.low = current;
      c.low_at = h.end;
    }
  }
  const auto moment = [&](uint16_t words, float value, uint32_t at) {
    return fill(words, "value", history_view::number(value, h.decimals, h.unit)) + " \u00B7 " +
           history_clock(at, h.hours == 168);
  };
  if (std::isfinite(c.high)) c.first_text = moment(txt::history_high, c.high, c.high_at);
  if (std::isfinite(c.low)) c.second_text = moment(txt::history_low, c.low, c.low_at);
}

// The words over a timeline: the state now, how long it was the active one, and how often that began.
inline void history_state_words(const Tile &t) {
  auto &c = history_chart;
  const auto &h = history;
  c.value_text = history_words(t);
  if (!c.ready || h.active < 0) return;
  const auto &active = h.states[h.active];
  c.first_text = active.label + " \u00B7 " + history_view::duration(active.seconds);
  if (h.began) c.second_text = plural(txt::history_times, h.began);
}

inline void history_switch_event(lv_event_t *e) {
  if (detail_index >= model.count) return;
  auto &tile = model.tiles[detail_index];
  auto *control = lv_event_get_target_obj(e);
  const bool allowed = fresh() && tile.available() && !tile.waiting(esphome::millis()) &&
                       screen_input::touch_guard.accept(esphome::millis(), 350);
  const bool on = tile.state == "on";
  // A tap that may not act leaves the switch where the tile is; one that may is a wish (docs/OPTIMISTIC.md).
  if (allowed && lv_obj_has_state(control, LV_STATE_CHECKED) != on) toggle_wish(tile);
  else lv_obj_set_state(control, LV_STATE_CHECKED, on);
}

// The switch at the right of the value, for what can be switched. As the settings' pill: on a glass of ink an off
// switch is a rim with a knob of ink in it (theme::toggle_knob).
inline void history_make_switch(const Tile &t, const kit::Rect &at) {
  auto *o = history_switch = lv_switch_create(detail_root);
  const auto on = [](lv_part_t part) { return static_cast<lv_style_selector_t>(part) | LV_STATE_CHECKED; };
  kit::place(o, at);
  lv_obj_set_style_bg_color(o, theme::color(theme::SWITCH_OFF), LV_PART_MAIN);
  lv_obj_set_style_bg_color(o, lv_color_hex(theme::ha::SWITCH_ON), on(LV_PART_INDICATOR));
  theme::rim(o, true);
  lv_obj_set_style_bg_color(o, lv_color_hex(theme::toggle_knob(false)), LV_PART_KNOB);
  lv_obj_set_style_bg_color(o, lv_color_hex(theme::toggle_knob(true)), on(LV_PART_KNOB));
  lv_obj_set_style_opa(o, LV_OPA_50, LV_STATE_DISABLED);
  if (t.state == "on") lv_obj_add_state(o, LV_STATE_CHECKED);
  lv_obj_add_event_cb(o, history_switch_event, LV_EVENT_VALUE_CHANGED, nullptr);
  waits(o);
}

// The value large at the left, the two lines about it at the right, with the switch after them. Returns where the card
// goes on.
inline int history_header(const Tile &t, const CardPage &page) {
  auto &c = history_chart;
  const bool large = ui::large();
  const lv_font_t *const big = history_value_font(), *const text = history_text_font();
#if SCREEN_ROUND
  const int row = std::max(ui::px(large ? 84 : 50), detail_bar::bottom() + ui::px(large ? 8 : 4));
  const int row_h = lv_font_get_line_height(big), text_h = lv_font_get_line_height(text);
  const int in = std::max(ui::px(4), page.pad / 2);
#else
  const int row = ui::px(large ? 84 : 50), row_h = lv_font_get_line_height(big), text_h = lv_font_get_line_height(text);
  const int in = page.pad + ui::px(large ? 8 : 4);
#endif
  int right = page.width - in;
  if (t.is_switch()) {
    const int w = ui::px(large ? 84 : 52), h = ui::px(large ? 46 : 28);
    history_make_switch(t, {right - w, row + (row_h - h) / 2, w, h});
    right -= w + ui::px(large ? 14 : 8);
  }
  c.head_x = in;
  c.head_w = std::max(40, right - in);
  c.head_y = row + row_h / 2;
  const auto aside = [&](const std::string &words, int y) {
    return kit::words(
        detail_root, words,
        {.x = in, .y = y, .w = c.head_w, .font = text, .ink = theme::MUTED, .align = LV_TEXT_ALIGN_RIGHT});
  };
  c.value = kit::words(detail_root, c.value_text, {.x = in, .y = row, .w = c.head_w, .font = big});
  c.first = aside(c.first_text, c.head_y - text_h);
  c.second = aside(c.second_text, c.head_y);
  history_head();
  return row + std::max(row_h, 2 * text_h) + ui::px(large ? 10 : 4);
}

// The slider of a number that can be set. It is dragged, so it keeps a hand's width however wide the graph is.
inline int history_slider(const Tile &t, const CardPage &page, int top) {
  const bool large = ui::large();
  const int h = ui::px(large ? 24 : 14);
  const auto bar = overlay_card::reach(page.width, page.width - 2 * page.pad - ui::px(large ? 28 : 20));
  kit::slider(detail_root, {.at = {bar.x, top + ui::px(large ? 10 : 5), bar.w, h},
                            .grip = kit::Grip::ROUND,
                            .track = theme::tint(theme::ha::LIGHT_BLUE, 64),
                            .fill = theme::ACCENT,
                            .knob = theme::SLIDER_KNOB,
                            .value = slider_value(t),
                            .handle = ui::px(6),
                            .on_move = slider_event,
                            .user = (void *) (uintptr_t) detail_index});
  return top + h + ui::px(large ? 22 : 12);
}

// The graph, or what the card says while there is none.
inline void history_graph(const kit::Rect &at, float current) {
  auto &c = history_chart;
  const auto &h = history;
  const bool large = ui::large();
  const lv_font_t *const text = history_text_font(), *const small = small_font ? small_font : detail_font;
  detail_card(at.x, at.y, at.w, at.h);
  const bool empty =
      c.line ? std::none_of(h.has, h.has + history_view::PARTS, [](bool has) { return has; }) : h.states.empty();
  if (!c.ready || empty)
    c.status = kit::words(detail_root, tr(c.ready ? txt::history_empty : txt::history_loading),
                          {.x = at.x,
                           .y = at.y + (at.h - lv_font_get_line_height(text)) / 2,
                           .w = at.w,
                           .font = text,
                           .ink = theme::SUBTLE,
                           .align = LV_TEXT_ALIGN_CENTER});
  else if (c.line) render_history_line(large, at, small, current);
  else render_history_timeline(large, at, small);
}

inline void render_history_detail(const CardPage &page) {
  auto &t = page.t;
  auto &c = history_chart;
  const bool large = ui::large();
  const int wide = page.width - 2 * page.pad;
  history_forget();
  // Asked once per opening and range; again after 30 s without an answer (see tick).
  if (history_asked_entity != t.entity || history_asked_hours != history_hours ||
      (!history_fits(t) && esphome::millis() - history_asked_at > 30000))
    history_request(t.entity, history_hours);
  c.ready = history_fits(t);
  c.line = c.ready ? history.line : history_line_guess(t);
  c.accent = tile_controls::accent(t);
  c.first_text.clear();
  c.second_text.clear();
  const float current = history_number(t);
  if (c.line) history_line_words(t, current);
  else history_state_words(t);

  int top = history_header(t, page);
  if (t.domain() == Domain::NUMBER || t.domain() == Domain::INPUT_NUMBER) top = history_slider(t, page, top);
  const int ranges_h = kit::choices(), ranges_y = page.height - ui::px(large ? 16 : 6) - ranges_h;
  history_graph({page.pad, top, wide, ranges_y - ui::px(large ? 10 : 5) - top}, current);
  // The graph took the glass; the keys under it keep a hand's width and stand in the middle of the card.
  const auto keys = overlay_card::reach(page.width, wide);
  history_ranges(keys.x, ranges_y, keys.w, ranges_h, page.height);
  card_shaped(t, picture_card_shape);
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
