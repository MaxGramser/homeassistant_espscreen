// The calendar card's grids (module calendar_grid, docs/MODULES.md): today and the next days side by side on a wide
// card, the week (days as columns, hours as rows) on a card and on the full screen, and the month. Only a full screen
// has them; included by calendar_card.h inside its namespace and inside #ifdef SD_MOD_CALENDAR_GRID, after the helpers
// both tiers share (gutter, fit_days, week_fits, week_start). Its test: tests/test_calendar_card.cpp.
// ESPHome also includes every header of a component on its own (esphome.h): there this file is empty, which is what
// CALENDAR_CARD_PARTS is for.
#ifdef CALENDAR_CARD_PARTS
// Columns: today and the next days side by side, the event of the moment above the first.
inline void columns(Pen &p, int x, int y, int w, int h, const Data &d, Moment t, const Options &o, const Words &wd,
                    int n) {
  const auto &m = p.m;
  const Status s = status(d, t, o);
  const int gap = P(12, 6), cw = (w - (n - 1) * gap) / n, mp = module_pad();
  for (int k = 0; k < n; ++k) {
    const int day = t.day + k, cx = x + k * (cw + gap);
    if (day > d.to) break;
    p.box(cx, y, cw, h, Paint{TRACK}, module_radius());
    const int W = cw - 2 * mp;
    p.text(cx + mp, y + mp, W, SMALL, day == t.day ? Paint{NOW} : Paint{MUTED}, short_day(wd, d, day, t.day));
    int yy = y + mp + L(m, SMALL) + P(8, 4);
    if (k == 0 && s.now >= 0 && yy + up_next_min(m) <= y + h - mp) {
      up_next(p, cx + mp / 2, yy, cw - mp, up_next_min(m), d, t, o, wd);
      yy += up_next_min(m) + P(8, 4);
    }
    const auto items = coming(d, t, s, day, day);
    int i = 0;
    const int cnt = (int) items.size();
    for (; i < cnt; ++i) {
      const int rh = row_of(m, d.events[items[i]]);
      const bool more_after = i < cnt - 1;
      if (yy + rh > y + h - mp || (more_after && yy + rh + P(8, 4) + L(m, meta_face()) > y + h - mp)) break;
      event_line(p, cx + mp, yy, W, d, d.events[items[i]], items[i], wd);
      yy += rh + P(10, 4);
    }
    if (i < cnt)
      p.text(cx + mp, std::min(yy, y + h - mp - L(m, meta_face())), W, meta_face(), Paint{MUTED},
             with(wd.more, std::to_string(cnt - i)));
    else if (cnt == 0 && !(k == 0 && s.now >= 0)) p.text(cx + mp, yy, W, meta_face(), Paint{MUTED}, wd.nothing);
  }
}

// ---- The week: days as columns, hours as rows.
struct Lane {
  int index, lane, lanes;
};

inline std::vector<Lane> lanes_of(const Data &d, int day) {
  std::vector<int> evs;
  for (size_t i = 0; i < d.events.size(); ++i)
    if (!banded(d.events[i]) && on_day(d.events[i], day)) evs.push_back((int) i);
  std::stable_sort(evs.begin(), evs.end(),
                   [&](int a, int b) { return start_in(d.events[a], day) < start_in(d.events[b], day); });
  std::vector<Lane> out;
  std::vector<int> ends;
  size_t cluster = 0;
  int cluster_end = -1;
  auto close = [&]() {
    const int n = std::max(1, (int) ends.size());
    for (size_t i = cluster; i < out.size(); ++i) out[i].lanes = n;
    ends.clear();
    cluster = out.size();
  };
  for (int i : evs) {
    const int a = start_in(d.events[i], day), z = end_in(d.events[i], day);
    if (a >= cluster_end && !out.empty()) close();
    int lane = -1;
    for (int k = 0; k < (int) ends.size(); ++k)
      if (ends[k] <= a) {
        lane = k;
        break;
      }
    if (lane < 0) {
      lane = (int) ends.size();
      ends.push_back(0);
    }
    ends[lane] = z;
    cluster_end = std::max(cluster_end, z);
    out.push_back({i, lane, 1});
  }
  close();
  return out;
}

struct WeekShape {
  int d0 = 0, days = 7, gw = 0, cw = 0;
  int h0 = 8, h1 = 20, hour_h = 0;
  bool bare = false;
};

// The day heads of a week: the name quiet, the date in ink, today's date white in a red circle. A tap picks the day.
inline int week_heads(Pen &p, int x, int y, const WeekShape &ws, const Data &d, Moment t, const Words &wd) {
  const auto &m = p.m;
  const Face num = num_face();
  if (ws.bare) {
    const int hh = L(m, SMALL) + L(m, num) + P(6, 3);
    for (int k = 0; k < ws.days; ++k) {
      const int day = ws.d0 + k, cx = x + ws.gw + k * ws.cw;
      const Date dt = date_of(d, day);
      const bool weekend = dt.weekday >= 5;
      p.text(cx, y, ws.cw, SMALL, Paint{weekend ? SUBTLE : MUTED}, wd.letters[dt.weekday], CENTRE);
      const std::string ds = std::to_string(dt.day);
      if (day == t.day) {
        const int c = L(m, num), cwid = std::max(c, m.width(num, ds) + P(8, 4));
        p.box(cx + (ws.cw - cwid) / 2, y + L(m, SMALL), cwid, c, Paint{NOW}, c / 2);
        p.text(cx + (ws.cw - cwid) / 2, y + L(m, SMALL), cwid, num, Paint{ON_NOW}, ds, CENTRE);
      } else p.text(cx, y + L(m, SMALL), ws.cw, num, Paint{weekend ? SUBTLE : INK}, ds, CENTRE);
      p.hit(cx, y, ws.cw, hh, HIT_DAY, day);
    }
    return hh;
  }
  const int hh = header_h(m);
  for (int k = 0; k < ws.days; ++k) {
    const int day = ws.d0 + k, cx = x + ws.gw + k * ws.cw;
    const Date dt = date_of(d, day);
    const bool weekend = dt.weekday >= 5;
    const std::string name = wd.days[dt.weekday], ds = std::to_string(dt.day);
    const int nw = m.width(SMALL, name), dw = m.width(num, ds), sp = P(6, 3), circ = L(m, num) + P(2, 0);
    const int cwid = std::max(circ, dw + P(10, 6)), tw = nw + sp + (day == t.day ? cwid : dw),
              x0 = cx + std::max(0, (ws.cw - tw) / 2);
    p.text(x0, y + (hh - L(m, SMALL)) / 2 + P(2, 1), nw + 2, SMALL, Paint{weekend ? SUBTLE : MUTED}, name);
    if (day == t.day) {
      p.box(x0 + nw + sp, y + (hh - circ) / 2, cwid, circ, Paint{NOW}, circ / 2);
      p.text(x0 + nw + sp, y + (hh - L(m, num)) / 2, cwid, num, Paint{ON_NOW}, ds, CENTRE);
    } else p.text(x0 + nw + sp, y + (hh - L(m, num)) / 2, dw + 2, num, Paint{weekend ? SUBTLE : INK}, ds);
    p.hit(cx, y, ws.cw, hh, HIT_DAY, day);
  }
  return hh;
}

// All-day events (and timed ones of a day or more) in rows under the heads, spanning their days, stacked where they
// share one. Three rows at most: when more are stacked, the third says per day how many more there are, and a tap on it
// opens that day, which lists them all (Apple's "+2").
inline int all_day_rows(Pen &p, int x, int y, const WeekShape &ws, const Data &d, const Words &wd) {
  const auto &m = p.m;
  const int ah = allday_h(m), most = 3;
  std::vector<std::array<bool, 7>> used;
  std::vector<std::array<int, 3>> placed;  // event, first day, end day (exclusive), with its lane in `lane_of`
  std::vector<int> lane_of;
  for (size_t i = 0; i < d.events.size(); ++i) {
    const auto &e = d.events[i];
    if (!banded(e)) continue;
    const int a = std::max(day_of(e.start), ws.d0), z = std::min(day_of(e.end - 1) + 1, ws.d0 + ws.days);
    if (a >= z) continue;
    int lane = 0;
    for (;; ++lane) {
      if (lane >= (int) used.size()) used.push_back({});
      bool free = true;
      for (int k = a; k < z; ++k) free = free && !used[lane][k - ws.d0];
      if (free) break;
    }
    for (int k = a; k < z; ++k) used[lane][k - ws.d0] = true;
    placed.push_back({(int) i, a, z});
    lane_of.push_back(lane);
  }
  const int lanes = (int) used.size(), shown = lanes > most ? most - 1 : lanes;
  std::array<int, 7> hidden{};
  for (size_t j = 0; j < placed.size(); ++j) {
    const auto &e = d.events[placed[j][0]];
    const int a = placed[j][1], z = placed[j][2], lane = lane_of[j];
    if (lane >= shown) {
      for (int k = a; k < z; ++k) ++hidden[k - ws.d0];
      continue;
    }
    const int bx = x + ws.gw + (a - ws.d0) * ws.cw + P(2, 1), bw = (z - a) * ws.cw - P(4, 2);
    event_block(p, bx, y + lane * ah + P(2, 1), bw, ah - P(4, 2), e, false, P(6, 3));
    p.text(bx + P(8, 4), y + lane * ah + (ah - L(m, SMALL)) / 2, bw - P(16, 8), SMALL, cal(CAL_INK, e.cal),
           title_of(e, wd));
    p.hit(bx, y + lane * ah, bw, ah, HIT_EVENT, placed[j][0]);
  }
  if (shown < lanes)
    for (int k = 0; k < ws.days; ++k) {
      if (!hidden[k]) continue;
      const int cx = x + ws.gw + k * ws.cw, ty = y + shown * ah;
      p.text(cx + P(8, 4), ty + (ah - L(m, SMALL)) / 2, ws.cw - P(12, 6), SMALL, Paint{MUTED},
             "+" + std::to_string(hidden[k]));
      p.hit(cx, ty, ws.cw, ah, HIT_DAY, ws.d0 + k);
    }
  return std::min(lanes, most) * ah;
}

// The hours and their events, from h0 to h1 at hour_h a row, from y. `x` is the left of the hour column.
inline void week_grid(Pen &p, int x, int y, const WeekShape &ws, const Data &d, Moment t, const Words &wd, bool tags,
                      int tag_top, int tag_foot) {
  const auto &m = p.m;
  const int gridw = ws.cw * ws.days, gh = ws.hour_h * (ws.h1 - ws.h0), gx = x + ws.gw;
  for (int k = 0; k < ws.days; ++k)
    if (date_of(d, ws.d0 + k).weekday >= 5) p.box(gx + k * ws.cw, y, ws.cw, gh, Paint{SOFT});
  const bool now_shown = t.day >= ws.d0 && t.day < ws.d0 + ws.days && t.minute >= ws.h0 * 60 && t.minute < ws.h1 * 60;
  const int ny = y + (t.minute - ws.h0 * 60) * ws.hour_h / 60;
  for (int h = ws.h0; h <= ws.h1; ++h) {
    const int ly = y + (h - ws.h0) * ws.hour_h;
    p.box(gx, std::min(ly, y + gh - 1), gridw, 1, Paint{GRID});
    const bool near = now_shown && std::abs(ly - ny) < L(m, SMALL);
    if (near || h == ws.h1) continue;
    if (ws.bare) {
      // Only the number of the hour; on a 12-hour clock the 12-hour one (wd.clock writes 13:00 as "1 PM").
      const bool h12 = wd.clock && wd.clock(13 * 60).rfind("13", 0) != 0;
      if (h % 3 == 0)
        p.text(x, ly - L(m, SMALL) / 2, ws.gw - P(6, 3), SMALL, Paint{MUTED},
               std::to_string(h12 && h % 12 ? h % 12
                              : h12         ? 12
                                            : h),
               RIGHT);
      continue;
    }
    p.text(x, ly - L(m, SMALL) / 2, ws.gw - P(8, 4), SMALL, Paint{MUTED}, wd.clock(h * 60), RIGHT);
  }
  for (int k = 0; k <= ws.days; ++k) p.box(std::min(gx + k * ws.cw, gx + gridw - 1), y, 1, gh, Paint{GRID});
  const int T = t.at(), inset = P(3, 1);
  for (int k = 0; k < ws.days; ++k) {
    const int day = ws.d0 + k;
    for (auto &ln : lanes_of(d, day)) {
      const auto &e = d.events[ln.index];
      const int base = day * 1440;
      const int a = std::max(e.start - base, ws.h0 * 60), z = std::min(e.end - base, ws.h1 * 60);
      if (z <= a) continue;
      const int lw = (ws.cw - 2 * inset) / ln.lanes, bx = gx + k * ws.cw + inset + ln.lane * lw;
      const int by = y + (a - ws.h0 * 60) * ws.hour_h / 60 + 1, bh = std::max(P(14, 8), (z - a) * ws.hour_h / 60 - 2);
      const bool past = e.end <= T;
      event_block(p, bx, by, lw - P(2, 1), bh, e, past, P(6, 3));
      p.box(bx, by, P(4, 2), bh, cal(past ? CAL_KEY_PAST : CAL_KEY, e.cal), 0);
      p.hit(bx, by, lw, bh, HIT_EVENT, ln.index);
      if (ws.bare) continue;
      const int tx = bx + P(4, 2) + P(6, 3), tw = bx + lw - P(2, 1) - tx - P(4, 2);
      if (tw < P(16, 10) || bh < L(m, SMALL)) continue;
      const Paint ink = cal(past ? CAL_INK_PAST : CAL_INK, e.cal);
      // A short block (half an hour) still names itself: one line in the small face, in the middle of the block.
      const Face tf = bh - 2 * P(4, 1) >= L(m, title_face()) ? title_face() : SMALL;
      const int pad = tf == SMALL && bh - 2 * P(4, 1) < L(m, SMALL) ? (bh - L(m, SMALL)) / 2 : P(4, 1),
                room = bh - 2 * pad;
      const std::string title = title_of(e, wd);
      const int need = longest_word(m, tf, title) > tw ? 1 : lines_needed(m, tf, title, tw);
      const bool time_line = room >= need * L(m, tf) + L(m, SMALL) && e.end - e.start >= 45;
      const int lines = std::clamp(need, 1, std::max(1, (room - (time_line ? L(m, SMALL) : 0)) / L(m, tf)));
      const int used = p.para(tx, by + pad, tw, tf, ink, title, lines);
      if (time_line) p.text(tx, by + pad + used, tw, SMALL, ink, span(wd, e.start, e.end));
    }
  }
  // Hours out of the window are never lost in silence: a quiet tag at the top or foot of a day says how many.
  for (int k = 0; tags && k < ws.days; ++k) {
    int before = 0, after = 0;
    for (auto &e : d.events)
      if (!banded(e) && on_day(e, ws.d0 + k)) {
        if (end_in(e, ws.d0 + k) <= ws.h0 * 60) ++before;
        else if (start_in(e, ws.d0 + k) >= ws.h1 * 60) ++after;
      }
    for (int side = 0; side < 2; ++side) {
      const int n = side ? after : before;
      if (!n || (side ? tag_foot : tag_top) <= 0) continue;
      const std::string w = with(side ? wd.later : wd.earlier, std::to_string(n));
      const int tw = std::min(ws.cw - 2 * inset, m.width(SMALL, w) + P(14, 6)), th = L(m, SMALL) + P(2, 0);
      const int ty = side ? y + gh + (tag_foot - th) / 2 : y - tag_top + (tag_top - th) / 2;
      p.box(gx + k * ws.cw + (ws.cw - tw) / 2, ty, tw, th, Paint{TRACK}, th / 2);
      p.text(gx + k * ws.cw + (ws.cw - tw) / 2, ty + (th - L(m, SMALL)) / 2, tw, SMALL, Paint{MUTED}, w, CENTRE);
    }
  }
  // Now: a red line across the week, strong over today, with the time in a red tag in the hour column.
  if (now_shown) {
    p.box(gx, ny, gridw, 1, Paint{NOW}, 0, 90);
    const int tx = gx + (t.day - ws.d0) * ws.cw;
    p.box(tx, ny - 1, ws.cw, P(2, 2), Paint{NOW});
    const int dot = P(10, 6);
    p.box(std::max(gx, tx - dot / 2), ny - dot / 2 + 1, dot, dot, Paint{NOW}, dot / 2);
    if (!ws.bare) {
      const std::string nt = wd.clock(t.minute);
      const int tw = m.width(SMALL, nt) + P(10, 4), th = L(m, SMALL) + P(2, 0);
      p.box(x + std::max(0, ws.gw - P(6, 2) - tw), ny - th / 2, tw, th, Paint{NOW}, th / 2);
      p.text(x + std::max(0, ws.gw - P(6, 2) - tw), ny - th / 2 + (th - L(m, SMALL)) / 2, tw, SMALL, Paint{ON_NOW}, nt,
             CENTRE);
    }
  }
}

// The hours a week shows: the events' hours, eight to eight at least, in `rows` rows around now when not all fit.
inline void hours_of(WeekShape &ws, const Data &d, Moment t, int rows) {
  int h0 = 8, h1 = 20;
  for (int k = 0; k < ws.days; ++k)
    for (auto &e : d.events)
      if (!banded(e) && on_day(e, ws.d0 + k)) {
        h0 = std::min(h0, start_in(e, ws.d0 + k) / 60);
        h1 = std::max(h1, (end_in(e, ws.d0 + k) + 59) / 60);
      }
  h0 = std::max(0, h0);
  h1 = std::min(24, h1);
  if (rows > 0 && h1 - h0 > rows) {
    const int start = std::clamp(t.minute / 60 - rows / 3, h0, h1 - rows);
    h0 = start;
    h1 = start + rows;
  }
  ws.h0 = h0;
  ws.h1 = h1;
}

// A week on a card: heads, all-day rows and a window of hours (no scrolling on a page: AGENTS.md).
inline void week(Pen &p, int x, int y, int w, int h, const Data &d, Moment t, const Words &wd, bool bare = false,
                 const Options &o = Options{}) {
  const auto &m = p.m;
  WeekShape ws;
  ws.bare = bare;
  ws.days = bare ? 7 : fit_days(m, w);
  // A week on a wall starts today: the days to come, not the ones gone since Monday (as Skylight's users keep it).
  ws.d0 = week_start(d, t, o);
  ws.gw = bare ? m.width(SMALL, "00") + P(10, 6) : gutter(m, &wd);
  ws.cw = (w - ws.gw) / ws.days;
  int yy = y + week_heads(p, x, y, ws, d, t, wd);
  if (!bare) yy += all_day_rows(p, x, yy, ws, d, wd);
  const int top_pad = L(m, SMALL) / 2, avail = y + h - yy - top_pad - P(4, 2);
  const int unit = bare ? P(14, 8) : hour_pref(m);
  WeekShape probe = ws;
  hours_of(probe, d, t, 0);
  if (o.hours_to > o.hours_from) {
    probe.h0 = o.hours_from;
    probe.h1 = o.hours_to;
  }
  const int range = probe.h1 - probe.h0, pref = std::max(1, avail / unit),
            least = std::max(1, avail / (bare ? P(14, 8) : hour_min(m)));
  const int rows = range <= pref ? range : std::max(pref, std::min({range, 8, least}));
  hours_of(ws, d, t, rows);
  if (o.hours_to > o.hours_from) {
    ws.h0 = o.hours_from;
    ws.h1 = o.hours_to;
    if (ws.h1 - ws.h0 > rows) {
      const int start = std::clamp(t.minute / 60 - rows / 3, ws.h0, ws.h1 - rows);
      ws.h0 = start;
      ws.h1 = start + rows;
    }
  }
  bool before = false, after = false;
  for (int k = 0; !bare && k < ws.days; ++k)
    for (auto &e : d.events)
      if (!banded(e) && on_day(e, ws.d0 + k)) {
        before |= end_in(e, ws.d0 + k) <= ws.h0 * 60;
        after |= start_in(e, ws.d0 + k) >= ws.h1 * 60;
      }
  const int strip = L(m, SMALL) + P(6, 3), tt = before ? strip : 0, tf = after ? strip : 0;
  ws.hour_h = std::max(1, (avail - tt - tf) / std::max(1, ws.h1 - ws.h0));
  week_grid(p, x, yy + top_pad + tt, ws, d, t, wd, !bare, tt, tf);
}

// The month (a glance, after Fantastical's and Apple's): six weeks, a dot per calendar with something that day, or on
// large cells the first titles; today in red, the chosen day on a grey pad. Wide glass keeps the chosen day's events
// beside it.
// Returns whether the chosen day's events stand with the month (beside it, or under it on square and tall glass): a tap
// on a day then only changes that list; else it opens the day.
// The ISO 8601 number of the week a day lies in (its Thursday's year counts).
inline int iso_week(const Data &d, int day) {
  const int thursday = day - date_of(d, day).weekday + 3;
  const Date th = date_of(d, thursday);
  int yday = th.day - 1;
  for (int mo = 1; mo < th.month; ++mo) yday += days_in(th.year, mo);
  return yday / 7 + 1;
}

inline bool month(Pen &p, int x, int y, int w, int h, const Data &d, Moment t, const Words &wd, int sel,
                  int months_ahead, bool numbers = false) {
  const auto &m = p.m;
  const bool side = w >= ui::mm(150) && w * 10 >= h * 14;
  // Square and tall glass (the 4-inch Guition, standing screens): the month on top, the chosen day's events under it,
  // as the iPhone's Calendar keeps them; the month then takes the control face for its numbers and shows dots.
  const Face hf = large() ? HEADLINE : CONTROL;
  const int list_min = L(m, hf) + P(10, 5) + 2 * event_row(m) + P(20, 10);
  const bool below = !side && h * 10 >= w * 8 && h * 42 / 100 >= list_min;
  const Face num = below ? CONTROL : num_face();
  // The grid: the Monday on or before the first of the month on show.
  int offset_first = t.day - (date_of(d, t.day).day - 1);
  for (int k = 0; k < months_ahead; ++k) {
    const Date f = date_of(d, offset_first);
    offset_first += days_in(f.year, f.month);
  }
  for (int k = 0; k > months_ahead; --k) {
    const Date prev = date_of(d, offset_first - 1);
    offset_first -= days_in(prev.year, prev.month);
  }
  const Date mfirst = date_of(d, offset_first);
  const int g0 = offset_first - mfirst.weekday;
  const int rows = (mfirst.weekday + days_in(mfirst.year, mfirst.month) + 6) / 7;
  // A day with dots: the number (today's in its circle), a gap and a row of dots, in the middle of its cell with room
  // round them, so they stay on the chosen day's pad and off the lines. Under the month the list gives up height for
  // it.
  const int dot = P(8, 4), circle = L(m, num) + P(2, 0), dot_gap = P(4, 2), dots_h = circle + dot_gap + dot;
  const int head = L(m, SMALL) + P(8, 4);
  // The list under it keeps room for its heading, one event and its "N more" (a tap on the day opens all of them).
  const int list_least = L(m, hf) + P(10, 5) + event_row(m) + L(m, meta_face()) + P(12, 6);
  const int gh = below ? std::min(std::max(h * 56 / 100, head + rows * (dots_h + 2 * P(10, 5))), h - list_least) : h;
  const int mw = side ? w * 58 / 100 : w, gap = P(16, 8);
  // Week numbers: a narrow quiet column at the left of the weeks.
  const int nw = numbers ? m.width(SMALL, "00") + P(14, 6) : 0;
  const int ox = x + nw;
  const int cw = (mw - nw) / 7, ch = (gh - head) / rows;
  for (int k = 0; k < 7; ++k) p.text(ox + k * cw, y, cw, SMALL, Paint{k >= 5 ? SUBTLE : MUTED}, wd.days[k], CENTRE);
  const bool titles = ch >= L(m, num) + P(10, 6) + 2 * (L(m, SMALL) + P(4, 2));
  auto num_y = [&](int cy) { return titles ? cy + (below ? P(3, 2) : P(6, 3)) : cy + std::max(0, (ch - dots_h) / 2); };
  for (int r = 0; numbers && r < rows; ++r)
    p.text(x, num_y(y + head + r * ch + 1) + (circle - L(m, SMALL)) / 2, nw - P(6, 3), SMALL, Paint{SUBTLE},
           std::to_string(iso_week(d, g0 + 7 * r)), RIGHT);
  for (int r = 0; r <= rows; ++r) p.box(ox, std::min(y + head + r * ch, y + gh - 1), cw * 7, 1, Paint{GRID});
  for (int i = 0; i < rows * 7; ++i) {
    const int day = g0 + i, cx = ox + (i % 7) * cw, cy = y + head + (i / 7) * ch + 1;
    const Date dt = date_of(d, day);
    const bool in = dt.month == mfirst.month, weekend = (i % 7) >= 5;
    if (day == sel) p.box(cx + P(3, 1), cy + P(3, 1), cw - P(6, 2), ch - P(6, 3), Paint{TRACK}, P(10, 5));
    p.hit(cx, cy, cw, ch, HIT_DAY, day);
    const std::string ds = std::to_string(dt.day);
    const int ny = num_y(cy);
    if (day == t.day) {
      const int c = L(m, num) + P(2, 0), cwid = std::max(c, m.width(num, ds) + P(10, 6));
      p.box(cx + (cw - cwid) / 2, ny, cwid, c, Paint{NOW}, c / 2);
      p.text(cx + (cw - cwid) / 2, ny + (c - L(m, num)) / 2, cwid, num, Paint{ON_NOW}, ds, CENTRE);
    } else p.text(cx, ny, cw, num, Paint{!in || weekend ? SUBTLE : INK}, ds, CENTRE);
    const int top = titles ? ny + L(m, num) + (below ? P(2, 1) : P(6, 3)) : ny + circle + dot_gap;
    std::vector<int> evs;
    for (size_t k = 0; k < d.events.size(); ++k)
      if (on_day(d.events[k], day)) evs.push_back((int) k);
    if (titles && day >= d.from && day <= d.to) {
      const int lh = L(m, SMALL) + P(4, 2), fit_n = std::max(0, (cy + ch - P(4, 2) - top) / lh);
      for (int k = 0; k < (int) evs.size() && k < fit_n; ++k) {
        if (k == fit_n - 1 && (int) evs.size() > fit_n) {
          p.text(cx + P(6, 3), top + k * lh, cw - P(12, 6), SMALL, Paint{MUTED},
                 "+" + std::to_string((int) evs.size() - k));
          break;
        }
        const auto &e = d.events[evs[k]];
        p.box(cx + P(4, 2), top + k * lh, cw - P(8, 4), lh - P(2, 1), cal(in ? CAL_BLOCK : CAL_BLOCK_PAST, e.cal),
              P(4, 2));
        p.text(cx + P(10, 5), top + k * lh + (lh - P(2, 1) - L(m, SMALL)) / 2, cw - P(20, 10), SMALL,
               cal(in ? CAL_INK : CAL_INK_PAST, e.cal), title_of(e, wd));
      }
    } else {
      // Beyond the events the screen holds: the glance's own masks, one bit per calendar.
      uint8_t mask = 0;
      if (day >= d.from && day <= d.to)
        for (int k : evs) mask |= uint8_t(1u << std::min<int>(d.events[k].cal, 7));
      else if (day - d.glance_from >= 0 && day - d.glance_from < (int) d.glance.size())
        mask = d.glance[day - d.glance_from];
      std::vector<uint8_t> cals;
      for (uint8_t c = 0; c < 8; ++c)
        if (mask & (1u << c)) cals.push_back(c);
      if (cals.size() > 4) cals.resize(4);
      const int n = (int) cals.size(), dw = n * dot + std::max(0, n - 1) * P(4, 2), dx = cx + (cw - dw) / 2;
      for (int k = 0; k < n && top + dot <= cy + ch - 1; ++k)
        p.box(dx + k * (dot + P(4, 2)), top, dot, dot, cal(in ? CAL_KEY : CAL_KEY_PAST, cals[k]), dot / 2);
    }
  }
  if (side) {
    const int lx = x + mw + gap, lw = w - mw - gap;
    p.text(lx, y, lw, hf, Paint{INK}, long_day(wd, d, sel));
    day_list(p, lx, y + L(m, hf) + P(10, 5), lw, h - L(m, hf) - P(10, 5), d, t, Status{}, wd, sel);
  } else if (below) {
    // Compact rows under the month: the bar, the title and the time, as the agenda draws them.
    const int ly = y + gh + P(12, 6), bottom = y + h;
    p.text(x, ly, w, hf, Paint{INK}, long_day(wd, d, sel));
    std::vector<int> day;
    for (size_t k = 0; k < d.events.size(); ++k)
      if (on_day(d.events[k], sel)) day.push_back((int) k);
    std::stable_sort(day.begin(), day.end(), [&](int a, int b) {
      const auto &e1 = d.events[a], &e2 = d.events[b];
      if (all_day(e1) != all_day(e2)) return all_day(e1);
      return e1.start < e2.start;
    });
    int yy = ly + L(m, hf) + P(10, 5);
    const Face mf = meta_face();
    if (day.empty()) p.text(x, yy, w, mf, Paint{MUTED}, wd.nothing);
    for (size_t k = 0; k < day.size(); ++k) {
      const auto &e = d.events[day[k]];
      const int rh = row_of(m, e), left = (int) day.size() - (int) k - 1;
      if (yy + rh > bottom || (left > 0 && yy + rh + P(8, 4) + L(m, mf) > bottom)) {
        p.text(x, std::min(yy, bottom - L(m, mf)), w, mf, Paint{MUTED},
               with(wd.more, std::to_string((int) day.size() - (int) k)));
        break;
      }
      event_line(p, x, yy, w, d, e, day[k], wd, sel == t.day && !all_day(e) && e.end <= t.at());
      yy += rh + P(10, 4);
    }
  }
  return side || below;
}
#endif  // CALENDAR_CARD_PARTS
