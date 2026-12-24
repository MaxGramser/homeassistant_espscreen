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

// ---- The month: its days as a grid, and the chosen day's events beside or under it.
inline Face month_heading() { return large() ? HEADLINE : CONTROL; }

// The first day of the month `ahead` months from the one `today` lies in.
inline int month_start(const Data &d, int today, int ahead) {
  int first = today - (date_of(d, today).day - 1);
  for (; ahead > 0; --ahead) {
    const Date f = date_of(d, first);
    first += days_in(f.year, f.month);
  }
  for (; ahead < 0; ++ahead) {
    const Date before = date_of(d, first - 1);
    first -= days_in(before.year, before.month);
  }
  return first;
}

// The calendars with something on a day, one bit each: from its events, or beyond the days the screen holds events of
// from the glance's own masks.
inline uint8_t calendars_on(const Data &d, int day, const std::vector<int> &events) {
  uint8_t mask = 0;
  if (day >= d.from && day <= d.to)
    for (int k : events) mask |= uint8_t(1u << std::min<int>(d.events[k].cal, 7));
  else if (day - d.glance_from >= 0 && day - d.glance_from < (int) d.glance.size())
    mask = d.glance[day - d.glance_from];
  return mask;
}

inline std::vector<int> events_on(const Data &d, int day) {
  std::vector<int> out;
  for (size_t k = 0; k < d.events.size(); ++k)
    if (on_day(d.events[k], day)) out.push_back((int) k);
  return out;
}

struct MonthGrid {
  Pen &p;
  const Data &d;
  Moment t;
  const Words &wd;
  int sel;
  int x, y;
  bool below;                          // the chosen day's events stand under it
  Face num;                            // the days' numbers
  int month = 0, first = 0, rows = 0;  // the month on show; the grid's first day, the Monday on or before the first
  int ox = 0, cw = 0, ch = 0, h = 0;
  int head = 0;  // the weekdays' row
  int dot = 0, circle = 0, dot_gap = 0;
  bool titles = false;  // a cell has room for its events' titles; dots otherwise

  // A day with dots: the number (today's in its circle), a gap and a row of dots, in the middle of its cell with room
  // round them, so they stay on the chosen day's pad and off the lines.
  int dots_h() const { return this->circle + this->dot_gap + this->dot; }
  int row_y(int row) const { return this->y + this->head + row * this->ch; }
  int number_y(int cell_y) const {
    if (this->titles) return cell_y + (this->below ? P(3, 2) : P(6, 3));
    return cell_y + std::max(0, (this->ch - this->dots_h()) / 2);
  }

  void of_month(int ahead) {
    const int start = month_start(this->d, this->t.day, ahead);
    const Date at = date_of(this->d, start);
    this->month = at.month;
    this->first = start - at.weekday;
    this->rows = (at.weekday + days_in(at.year, at.month) + 6) / 7;
    this->dot = P(8, 4);
    this->circle = L(this->p.m, this->num) + P(2, 0);
    this->dot_gap = P(4, 2);
    this->head = L(this->p.m, SMALL) + P(8, 4);
  }

  // Its cells in `w` x `height`, behind a column of `numbers` pixels for the weeks' numbers.
  void fit(int w, int height, int numbers) {
    const auto &m = this->p.m;
    this->h = height;
    this->ox = this->x + numbers;
    this->cw = (w - numbers) / 7;
    this->ch = (height - this->head) / this->rows;
    this->titles = this->ch >= L(m, this->num) + P(10, 6) + 2 * (L(m, SMALL) + P(4, 2));
  }

  void draw(int numbers) const {
    for (int k = 0; k < 7; ++k)
      this->p.text(this->ox + k * this->cw, this->y, this->cw, SMALL, Paint{k >= 5 ? SUBTLE : MUTED}, this->wd.days[k],
                   CENTRE);
    // Week numbers: a narrow quiet column at the left of the weeks.
    for (int r = 0; numbers && r < this->rows; ++r)
      this->p.text(this->x, this->number_y(this->row_y(r) + 1) + (this->circle - L(this->p.m, SMALL)) / 2,
                   numbers - P(6, 3), SMALL, Paint{SUBTLE}, std::to_string(iso_week(this->d, this->first + 7 * r)),
                   RIGHT);
    for (int r = 0; r <= this->rows; ++r)
      this->p.box(this->ox, std::min(this->row_y(r), this->y + this->h - 1), this->cw * 7, 1, Paint{GRID});
    for (int i = 0; i < this->rows * 7; ++i) this->cell(i);
  }

  void cell(int i) const {
    const int day = this->first + i, cx = this->ox + (i % 7) * this->cw, cy = this->row_y(i / 7) + 1;
    const Date date = date_of(this->d, day);
    const bool in = date.month == this->month, weekend = (i % 7) >= 5;
    if (day == this->sel)
      this->p.box(cx + P(3, 1), cy + P(3, 1), this->cw - P(6, 2), this->ch - P(6, 3), Paint{TRACK}, P(10, 5));
    this->p.hit(cx, cy, this->cw, this->ch, HIT_DAY, day);
    const int ny = this->number_y(cy);
    this->number(cx, ny, day, std::to_string(date.day), !in || weekend);
    const auto events = events_on(this->d, day);
    const int under =
        this->titles ? L(this->p.m, this->num) + (this->below ? P(2, 1) : P(6, 3)) : this->circle + this->dot_gap;
    if (this->titles && day >= this->d.from && day <= this->d.to) this->day_titles(cx, ny + under, cy, events, in);
    else this->day_dots(cx, ny + under, cy, calendars_on(this->d, day, events), in);
  }

  void number(int cx, int ny, int day, const std::string &words, bool quiet) const {
    const auto &m = this->p.m;
    if (day != this->t.day) {
      this->p.text(cx, ny, this->cw, this->num, Paint{quiet ? SUBTLE : INK}, words, CENTRE);
      return;
    }
    const int w = std::max(this->circle, m.width(this->num, words) + P(10, 6)), left = cx + (this->cw - w) / 2;
    this->p.box(left, ny, w, this->circle, Paint{NOW}, this->circle / 2);
    this->p.text(left, ny + (this->circle - L(m, this->num)) / 2, w, this->num, Paint{ON_NOW}, words, CENTRE);
  }

  // As many of the day's events as its cell has lines for, the last line counting the rest.
  void day_titles(int cx, int top, int cy, const std::vector<int> &events, bool in) const {
    const int line = L(this->p.m, SMALL) + P(4, 2), count = (int) events.size(),
              fits = std::max(0, (cy + this->ch - P(4, 2) - top) / line);
    for (int k = 0; k < std::min(count, fits); ++k) {
      const int at = top + k * line;
      if (k == fits - 1 && count > fits) {
        this->p.text(cx + P(6, 3), at, this->cw - P(12, 6), SMALL, Paint{MUTED}, "+" + std::to_string(count - k));
        return;
      }
      const auto &e = this->d.events[events[k]];
      this->p.box(cx + P(4, 2), at, this->cw - P(8, 4), line - P(2, 1), cal(in ? CAL_BLOCK : CAL_BLOCK_PAST, e.cal),
                  P(4, 2));
      this->p.text(cx + P(10, 5), at + (line - P(2, 1) - L(this->p.m, SMALL)) / 2, this->cw - P(20, 10), SMALL,
                   cal(in ? CAL_INK : CAL_INK_PAST, e.cal), title_of(e, this->wd));
    }
  }

  // A dot for each calendar with something on the day, four at most.
  void day_dots(int cx, int top, int cy, uint8_t mask, bool in) const {
    if (top + this->dot > cy + this->ch - 1) return;
    std::vector<uint8_t> cals;
    for (uint8_t c = 0; c < 8 && cals.size() < 4; ++c)
      if (mask & (1u << c)) cals.push_back(c);
    const int n = (int) cals.size(), step = this->dot + P(4, 2), w = n * this->dot + std::max(0, n - 1) * P(4, 2),
              left = cx + (this->cw - w) / 2;
    for (int k = 0; k < n; ++k)
      this->p.box(left + k * step, top, this->dot, this->dot, cal(in ? CAL_KEY : CAL_KEY_PAST, cals[k]), this->dot / 2);
  }
};

// The chosen day under the month, in compact rows: the bar, the title and the time, as the agenda draws them.
inline void month_day(Pen &p, int x, int y, int w, int bottom, const Data &d, Moment t, const Words &wd, int sel) {
  const auto &m = p.m;
  const Face meta = meta_face();
  p.text(x, y, w, month_heading(), Paint{INK}, long_day(wd, d, sel));
  auto day = events_on(d, sel);
  std::stable_sort(day.begin(), day.end(), [&](int a, int b) {
    const auto &e1 = d.events[a], &e2 = d.events[b];
    if (all_day(e1) != all_day(e2)) return all_day(e1);
    return e1.start < e2.start;
  });
  y += L(m, month_heading()) + P(10, 5);
  if (day.empty()) p.text(x, y, w, meta, Paint{MUTED}, wd.nothing);
  for (size_t k = 0; k < day.size(); ++k) {
    const auto &e = d.events[day[k]];
    const int row = row_of(m, e), left = (int) (day.size() - k);
    if (y + row > bottom || (left > 1 && y + row + P(8, 4) + L(m, meta) > bottom)) {
      p.text(x, std::min(y, bottom - L(m, meta)), w, meta, Paint{MUTED}, with(wd.more, std::to_string(left)));
      return;
    }
    event_line(p, x, y, w, d, e, day[k], wd, sel == t.day && !all_day(e) && e.end <= t.at());
    y += row + P(10, 4);
  }
}

// The month on `w` x `h`. True when it lists the chosen day's events itself: beside it on a wide glass, or under it on
// a square or a tall one (the 4-inch Guition, standing screens), as the iPhone's Calendar keeps them; the month then
// takes the control face for its numbers and shows dots.
inline bool month(Pen &p, int x, int y, int w, int h, const Data &d, Moment t, const Words &wd, int sel,
                  int months_ahead, bool numbers = false) {
  const auto &m = p.m;
  const int heading = L(m, month_heading()) + P(10, 5);
  const bool side = w >= ui::mm(150) && w * 10 >= h * 14;
  const bool below = !side && h * 10 >= w * 8 && h * 42 / 100 >= heading + 2 * event_row(m) + P(20, 10);
  MonthGrid grid{p, d, t, wd, sel, x, y, below, below ? CONTROL : num_face()};
  grid.of_month(months_ahead);
  // Under the month the list gives up height for the dots, and keeps room for its heading, one event and its "N more"
  // (a tap on the day opens all of them).
  const int list_least = heading + event_row(m) + L(m, meta_face()) + P(12, 6);
  const int high =
      below ? std::min(std::max(h * 56 / 100, grid.head + grid.rows * (grid.dots_h() + 2 * P(10, 5))), h - list_least)
            : h;
  const int wide = side ? w * 58 / 100 : w, weeks = numbers ? m.width(SMALL, "00") + P(14, 6) : 0;
  grid.fit(wide, high, weeks);
  grid.draw(weeks);
  if (side) {
    const int left = x + wide + P(16, 8), room = w - wide - P(16, 8);
    p.text(left, y, room, month_heading(), Paint{INK}, long_day(wd, d, sel));
    day_list(p, left, y + heading, room, h - heading, d, t, Status{}, wd, sel);
  } else if (below) {
    month_day(p, x, y + high + P(12, 6), w, y + h, d, t, wd, sel);
  }
  return side || below;
}
#endif  // CALENDAR_CARD_PARTS
