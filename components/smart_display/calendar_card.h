#pragma once
// The calendar card: a Home Assistant calendar (or several on one card) that shows more as it gets more room, and a
// full screen a tap opens. This file only plans: what goes where, in which face and paint, and what a finger may hit.
// calendar_view.cpp paints a plan in one LVGL object per card, as the energy card does, so a week of events costs one
// object, not hundreds of labels (the CYD keeps its memory).
//
// The ladder (after Apple's widgets and the Watch, Fantastical, Superhuman, Readdle and Skylight: one thing per size,
// a tap opens instead of cramming, nothing hidden in silence):
//   Now      the head alone: the event of the moment (or Free) and until when, with a thin bar of how far it is.
//   Up next  the head and one block in the event's colour, its title as large as fits, never a word broken in two.
//   Agenda   up next and a few rows of what follows, the rest one quiet line.
//   Columns  a wide card: today and the next days side by side (Skylight's schedule).
//   Week     days as columns, hours as rows, a red line at now (four days of 16 mm, six readable hours).
// The full screen: a view key labelled with the view on show (Up next, Day, Week, Month), Today, back and forward.
// The week and a tall day scroll through the hours; the day has a strip of the week's days; the month a glance of
// dots or titles; a tapped event opens a sheet with everything Home Assistant knows of it.
// Every decision follows from the room and the board's faces and millimetres, never from a board's name.
// Its test: tests/test_calendar_card.cpp.
#include "ui_scale.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>
#include <tuple>
#include <vector>

namespace calendar_card {

// ---- The data the add-on sends (x.cal), relative to today in Home Assistant's time zone.
struct Event {
  int start = 0, end = 0;  // minutes from today 00:00 (negative: before today); an all-day event spans whole days
  uint8_t flags = 0;       // ALL_DAY, TENTATIVE, PRIVATE
  uint8_t cal = 0;         // which calendar of the card
  std::string title, place;
};

constexpr uint8_t ALL_DAY = 1, TENTATIVE = 2, PRIVATE = 4;
struct Data {
  int year = 0, month = 0, day = 0, weekday = 0;  // today; weekday 0 is Monday
  std::vector<uint32_t> colors;                   // one per calendar: Home Assistant's colour for it
  std::vector<std::string> names;                 // the calendars' names, for the event sheet
  std::vector<Event> events;                      // sorted by start
  int from = 0, to = 7;                           // days (from today) the events cover
  int left_out = 0;                               // events the message had no room for
  std::string notes;                              // the description of the event of the moment, or the next one
  bool asks = false;                              // the events are short: a tap asks the app for the rest (Detail)
  int glance_from = 0;                            // the month glance: its first day, from today
  std::vector<uint8_t> glance;                    // one mask per day from there: bit n = calendar n has something
  // "Status and booking" with booking on (the app sends it only for a calendar that takes new events): the calendar a
  // key books on, the place and the title the booking gets.
  std::string book_on, book_place, book_title;
};

// The rest of a tapped event, the app's answer when the events are short (Data::asks): its whole title, place and
// notes, for the event of that calendar, start and end.
struct Detail {
  int cal = -1, start = 0, end = 0;
  bool answered = false;
  std::string title, place, notes;
  bool of(const Event &e) const { return answered && e.cal == cal && e.start == start && e.end == end; }
};

inline bool all_day(const Event &e) { return e.flags & ALL_DAY; }
inline int day_of(int minute) { return minute >= 0 ? minute / 1440 : -((-minute + 1439) / 1440); }
inline bool on_day(const Event &e, int d) { return e.start < (d + 1) * 1440 && e.end > d * 1440; }
// A timed event of a day or more stands with the all-day ones in a week (as in Apple's and Google's calendars); a
// shorter one over midnight stands in both days' hours.
inline bool banded(const Event &e) { return all_day(e) || e.end - e.start >= 1440; }
// Where a timed event lies in the hours of `day`: its minutes from that midnight, cut to the day.
inline int start_in(const Event &e, int day) { return std::max(e.start - day * 1440, 0); }
inline int end_in(const Event &e, int day) { return std::min(e.end - day * 1440, 1440); }

// ---- The card's own choices (the tile's options, from the inspector).
struct Options {
  bool busy_free = false;            // "Free or busy": the head says Free, Starts soon or Busy, the title second
  int soon = 0;                      // minutes before an event that the head calls "Starts soon" (0: never)
  std::string start_view;            // the full screen's first view: "", "up_next", "day", "week", "month"
  bool from_monday = false;          // a week from its Monday instead of from today
  int hours_from = 0, hours_to = 0;  // the hours a week shows (0, 0: the events' own, eight to eight at least)
  bool week_numbers = false;         // the month's weeks numbered (ISO 8601, as most of Europe counts them)
  bool room = false;  // "Status and booking": the room's state in one large word, green or red (a door's sign)
  bool book = false;  // ... with keys that book it now (the app sends it only for a calendar that takes new events)
  int booking = -1;   // the end (minutes of the day) of a booking on its way: its key says so until the events come
};

// ---- What the card says, in the screen's language (calendar_view.cpp fills it from the screen's texts).
struct Words {
  std::string free, busy, starts_soon, private_title, all_day, today, tomorrow, nothing, nothing_more;
  std::string until, next, left, in, more, earlier, later, week, more_week, days_view;  // with {x} where a value goes
  std::array<std::string, 7> days, days_long, letters;
  std::array<std::string, 12> months, months_short;
  std::array<std::string, 4> views, view_notes;  // Up next, Day, Week, Month and a line under each in the choice
  std::string today_key;
  std::string booking;                       // a booking on its way ("Booking...")
  std::string calendars;                     // the heading of the calendars in the view choice
  std::string also;                          // "+{x} now": how many more events run at the same time (empty: not said)
  std::function<std::string(int)> clock;     // a minute of the day as the screen writes times
  std::function<std::string(int)> duration;  // minutes as the screen writes a span ("50 min", "2 h 10 min")
};

inline std::string with(const std::string &pattern, const std::string &value) {
  const auto at = pattern.find("{x}");
  return at == std::string::npos ? pattern + " " + value : pattern.substr(0, at) + value + pattern.substr(at + 3);
}

inline std::string span(const Words &w, int a, int b) {
  return w.clock((a % 1440 + 1440) % 1440) + " – " + w.clock((b % 1440 + 1440) % 1440);
}

inline std::string plain_duration(int minutes) {
  char b[24];
  if (minutes >= 1440 && minutes % 1440 == 0) snprintf(b, sizeof b, "%d d", minutes / 1440);
  else if (minutes < 60) snprintf(b, sizeof b, "%d min", minutes);
  else if (minutes % 60) snprintf(b, sizeof b, "%d h %d", minutes / 60, minutes % 60);
  else snprintf(b, sizeof b, "%d h", minutes / 60);
  return b;
}

inline std::string dur(const Words &w, int minutes) {
  return w.duration ? w.duration(minutes) : plain_duration(minutes);
}

// ---- The plan: rectangles, texts and the places a finger may hit, in the card's own coordinates.
enum Face : uint8_t { LABEL, SMALL, CONTROL, HEADLINE, VALUE, DIGITS, ICON, TILE_ICON, FACES };
enum Role : uint8_t {
  INK,
  MUTED,
  SUBTLE,
  TRACK,
  GRID,
  SOFT,
  CARD,
  KEY,
  NOW,
  ON_NOW,
  RAISED,
  RAISED_LINE,
  SCRIM,
  ACCENT,
  ACCENT_TINT,
  ON_TINT,
  ON_ICON,
  OFF_TINT,
  OFF_ICON,  // the head's circle while an event runs, and while none does
  CAL_KEY,
  CAL_BLOCK,
  CAL_INK,
  CAL_TRACK,  // a calendar's own colour, its pale block, words on it, a track
  CAL_KEY_PAST,
  CAL_BLOCK_PAST,
  CAL_INK_PAST,
  ROLES
};

struct Paint {
  Role role = INK;
  uint8_t cal = 0;
};

// Two colours a calendar never has: the room's free and busy (Home Assistant's green and red, calendar_paint.h).
constexpr uint8_t FREE_COLOUR = 254, BUSY_COLOUR = 255;
inline Paint cal(Role r, uint8_t c) { return Paint{r, c}; }
// `cw` > 0: drawn only inside (cx, cy, cw, ch), so a rounded shape can be cut to a strip of itself (the card's edge).
// `rim`: its line is at least the one a glass gives a shape (theme::shape_rim, the rim of paper on a glass of ink), for
// a part that stands over others as a key does (the keyboard's accent strip).
struct Box {
  int x = 0, y = 0, w = 0, h = 0, radius = 0;
  Paint paint;
  uint8_t opa = 255;
  int border = 0;
  Paint line;
  int cx = 0, cy = 0, cw = 0, ch = 0;
  bool rim = false;
};

enum Align : uint8_t { LEFT, CENTRE, RIGHT };
struct Text {
  int x = 0, y = 0, w = 0;
  Face face = SMALL;
  Paint paint;
  Align align = LEFT;
  std::string s;
};

enum HitKind : uint8_t {
  HIT_NONE,
  HIT_EVENT,
  HIT_DAY,
  HIT_VIEW_KEY,
  HIT_TODAY,
  HIT_PREV,
  HIT_NEXT,
  HIT_CLOSE,
  HIT_VIEW,
  HIT_SHEET,
  HIT_SCRIM,
  HIT_BOOK,  // a room's key that books it now: arg the minutes, the booking's end as minutes of the day
  HIT_CALENDAR
};  // a calendar's key in the view choice: arg the calendar, shown or hidden
struct Hit {
  int x = 0, y = 0, w = 0, h = 0;
  HitKind kind = HIT_NONE;
  int arg = 0;
};

struct Scene {
  std::vector<Box> boxes;
  std::vector<Text> texts;
  std::vector<Hit> hits;
  int height = 0;  // a scrolling part's full height
  // Where the layer above begins: the boxes and texts from these on are painted after all the others, so a part that
  // lies over the rest (the keyboard's accent strip) is not drawn through by the texts under it. None until lift().
  size_t above_boxes = SIZE_MAX, above_texts = SIZE_MAX;
  void lift() {
    above_boxes = boxes.size();
    above_texts = texts.size();
  }
  void clear() {
    boxes.clear();
    texts.clear();
    hits.clear();
    height = 0;
    above_boxes = above_texts = SIZE_MAX;
  }
};

// ---- The board: line heights and widths of its faces, and its icon circle.
struct Measure {
  std::array<int, FACES> line{};
  std::function<int(Face, const std::string &)> width;
  int circle = 54;  // the board's icon circle (TILE_ICON_SIZE)
};

inline int L(const Measure &m, Face f) { return m.line[f]; }

// ---- What differs between two plans of one place: the box around every shape that stands in one and not in the
// other, so a change paints that part of the glass again and not all of it. A tick on a to-do list is its row and its
// count; on paper that is a part the panel prints in a moment, where all of the glass is a whole refresh of seconds
// with a flash (docs/PAPER.md, "Printing"). Shapes are matched by what they are, not by their place in the plan, so a
// mark added to one row does not make every row after it count as changed. An empty area: nothing to paint.
struct Area {
  int x1 = 0, y1 = 0, x2 = -1, y2 = -1;
  bool empty() const { return x2 < x1 || y2 < y1; }
  void add(int x, int y, int w, int h) {
    if (w <= 0 || h <= 0) return;
    if (empty()) {
      x1 = x;
      y1 = y;
      x2 = x + w - 1;
      y2 = y + h - 1;
      return;
    }
    x1 = std::min(x1, x);
    y1 = std::min(y1, y);
    x2 = std::max(x2, x + w - 1);
    y2 = std::max(y2, y + h - 1);
  }
};

inline auto shape_key(const Box &b) {
  return std::tie(b.y, b.x, b.w, b.h, b.radius, b.paint.role, b.paint.cal, b.opa, b.border, b.line.role, b.line.cal,
                  b.cx, b.cy, b.cw, b.ch, b.rim);
}

inline auto shape_key(const Text &t) {
  return std::tie(t.y, t.x, t.w, t.face, t.paint.role, t.paint.cal, t.align, t.s);
}

// The shapes of one kind that stand in only one of the two lists, each handed to `mark`.
template <typename Shape, typename Mark>
void unmatched(const std::vector<Shape> &a, const std::vector<Shape> &b, Mark mark) {
  std::vector<const Shape *> x, y;
  x.reserve(a.size());
  y.reserve(b.size());
  for (const auto &s : a) x.push_back(&s);
  for (const auto &s : b) y.push_back(&s);
  const auto less = [](const Shape *p, const Shape *q) { return shape_key(*p) < shape_key(*q); };
  std::sort(x.begin(), x.end(), less);
  std::sort(y.begin(), y.end(), less);
  size_t i = 0, j = 0;
  while (i < x.size() || j < y.size()) {
    if (j == y.size() || (i < x.size() && less(x[i], y[j]))) mark(*x[i++]);
    else if (i == x.size() || less(y[j], x[i])) mark(*y[j++]);
    else {
      ++i;
      ++j;
    }
  }
}

// `slack`: what a glyph may reach past its line's box, on every side.
inline Area changed(const Scene &before, const Scene &after, const Measure &m, int slack = 4) {
  Area out;
  // Another layering paints the same shapes in another order: all of it.
  if (before.above_boxes != after.above_boxes || before.above_texts != after.above_texts) {
    for (const Scene *s : {&before, &after}) {
      for (const auto &b : s->boxes) out.add(b.x, b.y, b.w, b.h);
      for (const auto &t : s->texts) out.add(t.x - slack, t.y - slack, t.w + 2 * slack, L(m, t.face) + 2 * slack);
    }
    return out;
  }
  unmatched(before.boxes, after.boxes, [&](const Box &b) { out.add(b.x, b.y, b.w, b.h); });
  unmatched(before.texts, after.texts, [&](const Text &t) {
    if (!t.s.empty()) out.add(t.x - slack, t.y - slack, t.w + 2 * slack, L(m, t.face) + 2 * slack);
  });
  return out;
}

inline bool large() { return ui::large(); }
inline int P(int big, int small) { return ui::px(large() ? big : small); }
// The bold label face on the standard look; the compact look's label is 11 px, too small to read a list on the CYD,
// so it takes its 14 px control face for both lines (the second in the muted paint).
inline Face title_face() { return large() ? LABEL : CONTROL; }
inline Face meta_face() { return large() ? SMALL : CONTROL; }
inline Face num_face() { return large() ? HEADLINE : CONTROL; }

// A line that never leaves its box: too long ends in three dots.
// A date on a line too short for it loses whole words from its end, never half of one: "Wed 14" of "Wed 14 Oct",
// "14 – 20" of "14 – 20 Oct". One word that does not fit stays as it is, and the paint ends it in dots.
inline std::string whole_words(const Measure &m, Face f, const std::string &s, int w) {
  static const std::string DASH = " –";
  std::string out = s;
  while (m.width(f, out) > w) {
    const size_t space = out.rfind(' ');
    if (space == std::string::npos || space == 0) return s;
    out.resize(space);
    if (out.size() > DASH.size() && out.compare(out.size() - DASH.size(), DASH.size(), DASH) == 0)
      out.resize(out.size() - DASH.size());
  }
  return out;
}

inline std::string fit(const Measure &m, Face f, const std::string &s, int w) {
  if (w <= 0) return "";
  if (m.width(f, s) <= w) return s;
  std::string out = s;
  const std::string dots = "...";
  while (!out.empty()) {
    // Cut whole UTF-8 characters.
    do out.pop_back();
    while (!out.empty() && (static_cast<uint8_t>(out.back()) & 0xC0) == 0x80);
    if (!out.empty() && (static_cast<uint8_t>(out.back()) & 0x80)) {
      out.pop_back();
      continue;
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    if (m.width(f, out + dots) <= w) return out + dots;
  }
  return m.width(f, dots) <= w ? dots : "";
}

// Words wrapped onto at most `lines` lines; the last one ends in dots when the rest does not fit. A word wider than the
// box is never broken in two: it stands alone and ends in dots.
inline std::vector<std::string> wrap(const Measure &m, Face f, const std::string &s, int w, int lines) {
  std::vector<std::string> out, words;
  std::string cur;
  for (char c : s) {
    if (c == ' ') {
      if (!cur.empty()) words.push_back(cur);
      cur.clear();
    } else cur += c;
  }
  if (!cur.empty()) words.push_back(cur);
  std::string line;
  size_t i = 0;
  while (i < words.size() && (int) out.size() < lines) {
    const std::string trial = line.empty() ? words[i] : line + " " + words[i];
    if (m.width(f, trial) <= w || line.empty()) {
      if (line.empty() && m.width(f, words[i]) > w) {
        out.push_back(fit(m, f, words[i], w));
        ++i;
        line.clear();
        continue;
      }
      line = trial;
      ++i;
    } else {
      out.push_back(line);
      line.clear();
    }
  }
  if (!line.empty() && (int) out.size() < lines) out.push_back(line);
  if (i < words.size() && !out.empty()) {
    std::string rest = out.back();
    for (size_t k = i; k < words.size(); ++k) rest += " " + words[k];
    out.back() = fit(m, f, rest, w);
  }
  return out;
}

inline int lines_needed(const Measure &m, Face f, const std::string &s, int w) {
  return (int) wrap(m, f, s, w, 99).size();
}

inline int longest_word(const Measure &m, Face f, const std::string &s) {
  int most = 0;
  std::string cur;
  for (size_t i = 0; i <= s.size(); ++i) {
    if (i == s.size() || s[i] == ' ') {
      most = std::max(most, m.width(f, cur));
      cur.clear();
    } else cur += s[i];
  }
  return most;
}

// ---- Building a scene.
struct Pen {
  Scene &sc;
  const Measure &m;
  void box(int x, int y, int w, int h, Paint p, int radius = 0, uint8_t opa = 255) {
    if (w <= 0 || h <= 0) return;
    sc.boxes.push_back({x, y, w, h, radius, p, opa, 0, {}});
  }
  void framed(int x, int y, int w, int h, Paint p, Paint line, int radius, int border = 1) {
    if (w <= 0 || h <= 0) return;
    sc.boxes.push_back({x, y, w, h, radius, p, 255, border, line});
  }
  void text(int x, int y, int w, Face f, Paint p, const std::string &s, Align a = LEFT) {
    if (w <= 0 || s.empty()) return;
    sc.texts.push_back({x, y, w, f, p, a, fit(m, f, s, w)});
  }
  int para(int x, int y, int w, Face f, Paint p, const std::string &s, int lines) {
    const auto rows = wrap(m, f, s, w, lines);
    for (size_t i = 0; i < rows.size(); ++i) sc.texts.push_back({x, y + (int) i * L(m, f), w, f, p, LEFT, rows[i]});
    return (int) rows.size() * L(m, f);
  }
  void hit(int x, int y, int w, int h, HitKind k, int arg = 0) { sc.hits.push_back({x, y, w, h, k, arg}); }
};

// An event's block in its calendar's pale colour; a tentative one (Home Assistant's status tentative, which its own
// calendar stripes) is the card with a line in the calendar's colour round it: it reads on every glass and costs no
// stripes to draw.
inline void event_block(Pen &p, int x, int y, int w, int h, const Event &e, bool past, int radius) {
  if (e.flags & TENTATIVE)
    p.framed(x, y, w, h, Paint{CARD}, cal(past ? CAL_KEY_PAST : CAL_KEY, e.cal), radius, P(2, 1));
  else p.box(x, y, w, h, cal(past ? CAL_BLOCK_PAST : CAL_BLOCK, e.cal), radius);
}

// ---- What is on now.
struct Moment {
  int day = 0, minute = 0;
  int at() const { return day * 1440 + minute; }
};

struct Status {
  int now = -1, next = -1, also = 0;
  bool soon = false;
};

// A timed event that runs now wins over an all-day one (Home Assistant's state picks the earliest start, so a day-long
// event would hide the meeting); the next is the first that starts after now.
inline Status status(const Data &d, Moment t, const Options &o) {
  Status s;
  const int T = t.at();
  for (size_t i = 0; i < d.events.size(); ++i) {
    const auto &e = d.events[i];
    if (all_day(e)) continue;
    if (e.start <= T && T < e.end) {
      if (s.now < 0) s.now = (int) i;
      else ++s.also;
    } else if (e.start > T && (s.next < 0 || e.start < d.events[s.next].start)) s.next = (int) i;
  }
  if (s.next < 0)
    for (size_t i = 0; i < d.events.size(); ++i)
      if (all_day(d.events[i]) && d.events[i].start > T) {
        s.next = (int) i;
        break;
      }
  s.soon = s.now < 0 && s.next >= 0 && o.soon > 0 && !all_day(d.events[s.next]) && d.events[s.next].start - T <= o.soon;
  return s;
}

inline std::string title_of(const Event &e, const Words &w) {
  return (e.flags & PRIVATE) || e.title.empty() ? w.private_title : e.title;
}

// The date of a day from today (the month's day number), with the months' lengths.
inline int days_in(int year, int month) {
  static const int n[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  return month == 2 && ((year % 4 == 0 && year % 100) || year % 400 == 0) ? 29 : n[(month + 11) % 12];
}

struct Date {
  int year, month, day, weekday;
};

inline Date date_of(const Data &d, int offset) {
  Date r{d.year, d.month, d.day, ((d.weekday + offset) % 7 + 7) % 7};
  while (offset > 0) {
    if (++r.day > days_in(r.year, r.month)) {
      r.day = 1;
      if (++r.month > 12) {
        r.month = 1;
        ++r.year;
      }
    }
    --offset;
  }
  while (offset < 0) {
    if (--r.day < 1) {
      if (--r.month < 1) {
        r.month = 12;
        --r.year;
      }
      r.day = days_in(r.year, r.month);
    }
    ++offset;
  }
  return r;
}

inline std::string short_day(const Words &w, const Data &d, int day, int today) {
  if (day == today) return w.today;
  if (day == today + 1) return w.tomorrow;
  const Date dt = date_of(d, day);
  // A week or more away the day names its month too ("Wed 4 Nov"): "Wed 4" would read as this week's.
  const bool far = std::abs(day - today) >= 7 && !w.months_short[dt.month - 1].empty();
  return w.days[dt.weekday] + " " + std::to_string(dt.day) + (far ? " " + w.months_short[dt.month - 1] : "");
}

inline std::string long_day(const Words &w, const Data &d, int day) {
  const Date dt = date_of(d, day);
  return w.days_long[dt.weekday] + " " + std::to_string(dt.day) + " " + w.months[dt.month - 1];
}

inline std::string at_time(const Words &w, const Data &d, int minute, int today, bool end = false) {
  const int day = day_of(end ? minute - 1 : minute), clock = ((minute % 1440) + 1440) % 1440;
  return day == today ? w.clock(clock) : short_day(w, d, day, today) + " " + w.clock(clock);
}

inline std::string when(const Words &w, const Data &d, const Event &e, int today) {
  return at_time(w, d, e.start, today);
}

// An event's times; one over midnight names its days ("Wed 22:00 – Thu 06:00").
inline std::string span_of(const Words &w, const Data &d, const Event &e) {
  const int a = day_of(e.start), z = day_of(e.end - 1);
  if (a == z) return span(w, e.start, e.end);
  return w.days[date_of(d, a).weekday] + " " + w.clock(((e.start % 1440) + 1440) % 1440) + " – " +
         w.days[date_of(d, z).weekday] + " " + w.clock(((e.end % 1440) + 1440) % 1440);
}

// How long a running event still goes: the time left ("50 min left", a night shift's "7 h left"); more than half a day
// on another day reads better as the day and time it ends ("Until Thu 17:00" over "26 h 50 left").
inline bool far_end(const Event &e, Moment t) { return day_of(e.end - 1) != t.day && e.end - t.at() > 720; }
inline std::string left_of(const Words &w, const Data &d, const Event &e, Moment t) {
  return far_end(e, t) ? with(w.until, at_time(w, d, e.end, t.day, true)) : with(w.left, dur(w, e.end - t.at()));
}

// The head's two lines on a small card: what runs (or Free), and until when or what comes next.
// `brief`: the second line when the whole one does not fit, the one thing it must say (until when, when the next
// starts).
struct HeadWords {
  std::string first, second, brief;
  bool on = false;
};

inline HeadWords head_words(const Data &d, Moment t, const Options &o, const Words &w, const std::string &name) {
  HeadWords h;
  const Status s = status(d, t, o);
  h.on = s.now >= 0;
  if (s.now >= 0) {
    const auto &e = d.events[s.now];
    const std::string until = with(w.until, at_time(w, d, e.end, t.day, true)),
                      left = far_end(e, t) ? "" : with(w.left, dur(w, e.end - t.at()));
    if (o.busy_free) {
      h.first = w.busy;
      h.second = until + " · " + title_of(e, w);
    } else {
      h.first = title_of(e, w);
      h.second = left.empty() ? until : until + " · " + left;
    }
    h.brief = until;
  } else if (s.next >= 0) {
    const auto &e = d.events[s.next];
    if (s.soon) {
      h.first = w.starts_soon;
      h.second = with(w.in, dur(w, e.start - t.at())) + " · " + title_of(e, w);
      h.brief = with(w.in, dur(w, e.start - t.at()));
    } else {
      h.first = w.free;
      h.second = with(w.next, when(w, d, e, t.day)) + " · " + title_of(e, w);
      h.brief = with(w.next, when(w, d, e, t.day));
    }
  } else {
    h.first = w.free;
    h.second = h.brief = w.nothing;
  }
  (void) name;
  return h;
}

// ---- The head every tile has: the round icon, a bold first line, a quiet second line (runtime_tiles head_row's rule:
// the circle the board's size, the lines with the look's spacing, all in the middle of the room).
inline int head_gap() { return P(6, 1); }
inline int head_height(const Measure &m) { return std::max(m.circle, L(m, LABEL) + head_gap() + L(m, SMALL)); }
inline const char *GLYPH_ON = "\U000F00EF", *GLYPH_OFF = "\U000F00EE", *GLYPH_CLOSE = "\U000F0156",
                  *GLYPH_LEFT = "\U000F0141", *GLYPH_RIGHT = "\U000F0142", *GLYPH_MENU = "\U000F035D",
                  *GLYPH_CHECK = "\U000F012C", *GLYPH_PLACE = "\U000F07D9", *GLYPH_CLOCK = "\U000F0150",
                  *GLYPH_CALENDAR = "\U000F00ED";
inline void head(Pen &p, int x, int y, int w, int h, bool on, const std::string &first, const std::string &second,
                 const std::string &brief = "") {
  const auto &m = p.m;
  const int circle = std::max(1, std::min(m.circle, h)), gap = head_gap();
  const int block = std::max(circle, L(m, LABEL) + gap + L(m, SMALL)), y0 = y + std::max(0, (h - block) / 2);
  // A room lower than the two lines keeps the circle inside it (the lines may reach into the card's padding).
  const int cy = block > h ? y + (h - circle) / 2 : y0 + (block - circle) / 2;
  p.box(x, cy, circle, circle, Paint{on ? ON_TINT : OFF_TINT}, circle / 2);
  const Face g = circle >= P(40, 28) ? TILE_ICON : ICON;
  p.sc.texts.push_back(
      {x, cy + (circle - L(m, g)) / 2, circle, g, Paint{on ? ON_ICON : OFF_ICON}, CENTRE, on ? GLYPH_ON : GLYPH_OFF});
  const int tx = x + circle + P(10, 12), tw = w - (tx - x), th = L(m, LABEL) + gap + L(m, SMALL),
            ty = block > h ? y + (h - th) / 2 : y0 + (block - th) / 2;
  p.text(tx, ty, tw, LABEL, Paint{INK}, first);
  // A second line that does not fit says its one essential thing whole ("Until 15:00") rather than cut ("Until 15:00
  // · 50...").
  p.text(tx, ty + L(m, LABEL) + gap, tw, SMALL, Paint{MUTED},
         !brief.empty() && m.width(SMALL, second) > tw ? brief : second);
}

inline int module_pad() { return P(12, 6); }
inline int module_radius() { return P(14, 8); }
inline int row_gap() { return P(10, 4); }

// ---- Up next: the event of the moment, or the next one, in a block of its colour. The title takes the largest face
// in which it fits on two lines with every word whole; the time sits above it, how far it has come under it.
inline int up_next_min(const Measure &m) {
  return 2 * module_pad() + L(m, meta_face()) + P(6, 3) + L(m, title_face()) + P(10, 5) + P(6, 4);
}

inline void up_next(Pen &p, int x, int y, int w, int h, const Data &d, Moment t, const Options &o, const Words &wd) {
  const auto &m = p.m;
  const int mp = module_pad();
  const Face mf = meta_face();
  const Status s = status(d, t, o);
  const int i = s.now >= 0 ? s.now : s.next;
  if (i < 0) {
    p.box(x, y, w, h, Paint{TRACK}, module_radius());
    p.text(x + mp, y + (h - L(m, mf)) / 2, w - 2 * mp, mf, Paint{MUTED}, wd.nothing);
    return;
  }
  const auto &e = d.events[i];
  const bool running = s.now >= 0;
  const Paint ink = running ? cal(CAL_INK, e.cal) : Paint{INK}, soft = running ? cal(CAL_INK, e.cal) : Paint{MUTED};
  if (running) event_block(p, x, y, w, h, e, false, module_radius());
  else p.box(x, y, w, h, Paint{TRACK}, module_radius());
  p.hit(x, y, w, h, HIT_EVENT, i);
  const int bar = P(4, 3), tx = x + mp + bar + P(10, 6), W = x + w - mp - tx;
  p.box(x + mp, y + mp, bar, h - 2 * mp, cal(CAL_KEY, e.cal), bar / 2);
  std::string left_words, right_words;
  if (running) {
    left_words = all_day(e) ? wd.all_day : span_of(wd, d, e);
    right_words = left_of(wd, d, e, t);
  } else {
    const std::string at = all_day(e) ? wd.all_day : span_of(wd, d, e);
    left_words = (o.busy_free && s.soon ? wd.starts_soon : wd.next.substr(0, wd.next.find("{x}")));
    while (!left_words.empty() && left_words.back() == ' ') left_words.pop_back();
    const int day = day_of(e.start);
    left_words += (left_words.empty() ? "" : " · ") + (day == t.day ? at : short_day(wd, d, day, t.day) + " " + at);
    // Days away, the days count ("in 3 d"), not the hours of them.
    const int days = day_of(e.start) - t.day;
    right_words =
        with(wd.in, e.start - t.at() > 720 && days > 0 ? dur(wd, days * 1440) : dur(wd, std::max(1, e.start - t.at())));
  }
  const int rw = m.width(mf, right_words) + 2, lw = W - rw - P(8, 4);
  const bool both = m.width(mf, left_words) <= lw;
  p.text(tx, y + mp, both ? lw : W, mf, soft, left_words);
  if (both) p.text(tx + W - rw, y + mp, rw, mf, soft, right_words, RIGHT);
  const int bar_h = running ? P(6, 4) + P(10, 5) : 0, top = y + mp + L(m, mf) + P(6, 3),
            room = y + h - mp - bar_h - top;
  Face face = title_face();
  int lines = 1;
  const std::string title = title_of(e, wd);
  for (Face c : {VALUE, HEADLINE, title_face()}) {
    if (!L(m, c)) continue;
    const int need = lines_needed(m, c, title, W);
    if (need <= 2 && need * L(m, c) <= room && longest_word(m, c, title) <= W) {
      face = c;
      lines = need;
      break;
    }
  }
  lines = std::max(1, std::min(lines, room / std::max(1, L(m, face))));
  p.para(tx, top + std::max(0, (room - lines * L(m, face)) / 2), W, face, ink, title, lines);
  if (running) {
    const int bh = P(6, 4), by = y + h - mp - bh,
              done = std::clamp(1000 * (t.at() - e.start) / std::max(1, e.end - e.start), 0, 1000);
    // More than one event at a time: the bar leaves room at its end for how many more run now (a tap opens the day).
    const std::string also = s.also && !wd.also.empty() ? with(wd.also, std::to_string(s.also)) : "";
    const int aw = also.empty() ? 0 : m.width(mf, also) + P(12, 6), bw = W - aw;
    p.box(tx, by, bw, bh, cal(CAL_TRACK, e.cal), bh / 2);
    p.box(tx, by, std::max(bh, bw * done / 1000), bh, cal(CAL_KEY, e.cal), bh / 2);
    if (aw) p.text(tx + bw, by + bh / 2 - L(m, mf) / 2, aw, mf, soft, also, RIGHT);
  }
}

// ---- The rows of what follows.
inline int event_row(const Measure &m) { return L(m, title_face()) + P(2, 1) + L(m, meta_face()); }
inline int row_of(const Measure &m, const Event &e) { return all_day(e) ? L(m, title_face()) : event_row(m); }
inline int shown_day(const Event &e, int today) { return std::max(day_of(e.start), today); }
inline std::vector<int> coming(const Data &d, Moment t, const Status &s, int from = -9999, int to = 9999) {
  std::vector<int> out;
  const int T = t.at();
  for (size_t i = 0; i < d.events.size(); ++i) {
    const auto &e = d.events[i];
    if ((int) i == s.now || e.end <= T) continue;
    const int day = shown_day(e, t.day);
    if (day < from || day > to) continue;
    out.push_back((int) i);
  }
  std::stable_sort(out.begin(), out.end(), [&](int a, int b) {
    const auto &x = d.events[a], &y = d.events[b];
    const int dx = shown_day(x, t.day), dy = shown_day(y, t.day);
    if (dx != dy) return dx < dy;
    if (all_day(x) != all_day(y)) return all_day(x);
    return x.start < y.start;
  });
  return out;
}

inline void event_line(Pen &p, int x, int y, int w, const Data &d, const Event &e, int index, const Words &wd,
                       bool past = false) {
  const auto &m = p.m;
  const int bar = P(4, 3), h = row_of(m, e), tx = x + bar + P(10, 6), tw = w - (tx - x);
  p.box(x, y, bar, h, cal(past ? CAL_KEY_PAST : CAL_KEY, e.cal), bar / 2);
  p.hit(x, y, w, h, HIT_EVENT, index);
  if (all_day(e)) {
    const int aw = m.width(meta_face(), wd.all_day) + 2;
    p.text(tx, y, tw - aw - P(8, 4), title_face(), Paint{past ? MUTED : INK}, title_of(e, wd));
    p.text(tx + tw - aw, y + (h - L(m, meta_face())) / 2, aw, meta_face(), Paint{MUTED}, wd.all_day, RIGHT);
    return;
  }
  p.text(tx, y, tw, title_face(), Paint{past ? MUTED : INK}, title_of(e, wd));
  const std::string times = span_of(wd, d, e), with_place = times + (e.place.empty() ? "" : " · " + e.place);
  p.text(tx, y + L(m, title_face()) + P(2, 1), tw, meta_face(), Paint{MUTED},
         m.width(meta_face(), with_place) <= tw ? with_place : times);
}

// The list module: a grey block of rows grouped by day. Wide enough (70 mm), the date stands in a column at the left;
// narrow, a quiet day word heads each day. At most `cap` rows; the last line says how many more there are.
// `shown`: the event the up next block above already shows (the next one while nothing runs), left out of the rows.
// `h` ENDLESS makes the block as tall as its rows (the full screen's, which scrolls). Returns the block's height.
constexpr int ENDLESS = 1 << 20;
inline int list(Pen &p, int x, int y, int w, int h, const Data &d, Moment t, const Status &s, const Words &wd, int cap,
                int shown = -1) {
  const auto &m = p.m;
  const int mp = module_pad(), W = w - 2 * mp, bottom = y + h - mp, gap = row_gap();
  const size_t block = p.sc.boxes.size();
  p.box(x, y, w, h, Paint{TRACK}, module_radius());
  auto items = coming(d, t, s);
  items.erase(std::remove(items.begin(), items.end(), shown), items.end());
  const Face mf = meta_face();
  if (items.empty()) {
    if (h == ENDLESS) h = p.sc.boxes[block].h = L(m, mf) + 2 * mp;
    p.text(x + mp, y + (h - L(m, mf)) / 2, W, mf, Paint{MUTED}, wd.nothing_more);
    return h;
  }
  const bool date_column = w >= ui::mm(70);
  const Face num = num_face();
  int widest_day = 0;
  for (auto &day_name : wd.days) widest_day = std::max(widest_day, m.width(SMALL, day_name));
  const int date_w = std::max(widest_day, m.width(num, "30")) + P(14, 8), caption_h = L(m, SMALL) + P(4, 2);
  // In the date column a day's first row is at least as tall as its date (the weekday over the number), so a day of
  // one all-day line never lets the next day's date run into it.
  const int date_h = L(m, SMALL) + L(m, num);
  auto row_h = [&](int k, bool first) {
    const int h = row_of(m, d.events[items[k]]);
    return first && date_column ? std::max(h, date_h) : h;
  };
  auto need_of = [&](int k, int day) {
    const int dd = shown_day(d.events[items[k]], t.day);
    const bool nd = dd != day;
    return row_h(k, nd) + (nd ? (date_column ? 0 : caption_h) : P(6, 2)) + (nd && day != -9999 ? gap : 0);
  };
  auto fitting = [&](int reserve) {
    int yy = y + mp, day = -9999, k = 0;
    for (; k < (int) items.size() && k < cap; ++k) {
      const int need = need_of(k, day), left = (int) items.size() - k - 1;
      if (yy + need + (left > 0 ? reserve : 0) > bottom) break;
      yy += need;
      day = shown_day(d.events[items[k]], t.day);
    }
    return k;
  };
  int show = fitting(gap + L(m, mf));
  if (show == 0) show = std::min((int) items.size(), std::max(1, fitting(0)));
  int yy = y + mp, day = -9999;
  for (int k = 0; k < show; ++k) {
    const auto &e = d.events[items[k]];
    const int dd = shown_day(e, t.day);
    const bool nd = dd != day;
    if (nd && day != -9999) yy += gap;
    if (nd) {
      if (date_column) {
        const Date dt = date_of(d, dd);
        const Paint c = dd == t.day ? Paint{NOW} : Paint{MUTED};
        p.text(x + mp, yy, date_w, SMALL, c, wd.days[dt.weekday]);
        p.text(x + mp, yy + L(m, SMALL), date_w, num, dd == t.day ? Paint{NOW} : Paint{INK}, std::to_string(dt.day));
      } else {
        p.text(x + mp, yy, W, SMALL, Paint{MUTED}, short_day(wd, d, dd, t.day));
        yy += caption_h;
      }
      day = dd;
    } else yy += P(6, 2);
    event_line(p, x + mp + (date_column ? date_w : 0), yy, W - (date_column ? date_w : 0), d, e, items[k], wd);
    yy += row_h(k, nd);
  }
  // "12 more this week" counts this week only. The app keeps the nearest events, so when the ones it sent reach past
  // Sunday, none of this week was left out; when they do not, the rest is said without the week ("40 more").
  const int sunday = 6 - d.weekday;
  bool past_week = false;
  for (const auto &e : d.events) past_week |= shown_day(e, t.day) > sunday;
  int week_rest = 0;
  for (int k = show; k < (int) items.size(); ++k) week_rest += shown_day(d.events[items[k]], t.day) <= sunday;
  const bool whole_week = past_week || d.left_out == 0;
  const int rest = whole_week ? week_rest : (int) items.size() - show + d.left_out;
  if (rest > 0 && yy + gap + L(m, mf) <= bottom) {
    p.text(x + mp + (date_column ? date_w : 0), yy + gap, W - (date_column ? date_w : 0), mf, Paint{MUTED},
           with(whole_week ? wd.more_week : wd.more, std::to_string(rest)));
    yy += gap + L(m, mf);
  }
  if (h == ENDLESS) h = p.sc.boxes[block].h = yy + mp - y;
  return h;
}

// ---- The week: days as columns, hours as rows.
// The hour column: as wide as the screen's longest hour ("00:00", or "10 PM" on a 12-hour clock).
inline int gutter(const Measure &m, const Words *wd = nullptr) {
  int w = m.width(SMALL, "00:00");
  for (int h = 0; wd && wd->clock && h < 24; ++h) w = std::max(w, m.width(SMALL, wd->clock(h * 60)));
  return w + P(10, 4);
}

// A day's head ("Wed 30") needs about six characters; the 16 mm a column needs for a title are more on every board.
inline int day_min(const Measure &m) { return std::max(ui::mm(16), m.width(SMALL, "000 00") + P(10, 6)); }
inline int fit_days(const Measure &m, int w) { return std::clamp((w - gutter(m)) / std::max(1, day_min(m)), 1, 7); }
inline int hour_min(const Measure &m) { return L(m, title_face()) + P(10, 4); }
inline int hour_pref(const Measure &m) { return 2 * L(m, SMALL) + P(4, 2); }
inline int header_h(const Measure &m) { return L(m, num_face()) + P(10, 4); }
inline int allday_h(const Measure &m) { return L(m, SMALL) + P(8, 4); }
// Four days of 16 mm and six hours tall enough that a half-hour event keeps its title (the full screen: three days).
inline bool week_fits(const Measure &m, int w, int h, bool card = true) {
  return fit_days(m, w) >= (card ? 4 : 3) && (h - header_h(m) - 2 * allday_h(m) - L(m, SMALL)) / hour_pref(m) >= 6;
}

inline int week_start(const Data &d, Moment t, const Options &o) {
  return o.from_monday ? t.day - date_of(d, t.day).weekday : t.day;
}

// The day's list, which the month keeps beside it (defined with the day view below).
inline int day_list(Pen &p, int x, int y, int w, int h, const Data &d, Moment t, const Status &s, const Words &wd,
                    int sel);
// The columns, the week on a card and the full screen, and the month.
#define CALENDAR_CARD_PARTS
#include "calendar_grid.h"
#undef CALENDAR_CARD_PARTS

// ---- "Status and booking": a room's sign. The state in one word as large as the faces go, in green or red, until
// when, what is on or comes next; on a free room the keys that book it now (15 min, 30 min, 1 h, until the next
// meeting), as many as fit before the next. A wide card keeps the room's day beside it. Too low for the word and its
// line, it says both in one ("Free · Until 13:30") and leaves booking to the full screen.
inline void pill(Pen &p, int x, int y, int w, int h, Paint fill, Paint ink, Face f, const std::string &s) {
  p.box(x, y, w, h, fill, h / 2);
  p.text(x, y + (h - L(p.m, f)) / 2, w, f, ink, s, CENTRE);
}

inline int room_min(const Measure &m) { return P(18, 8) * 2 + L(m, SMALL) + L(m, LABEL); }

// What the sign of a room knows: whether it is taken, the meeting that is on, or the next one.
struct RoomSign {
  Pen &p;
  const Data &d;
  const Moment t;
  const Options &o;
  const Words &wd;
  const Status s = status(d, t, o);
  const bool busy = s.now >= 0;
  const Event *const e = busy ? &d.events[s.now] : s.next >= 0 ? &d.events[s.next] : nullptr;
  const bool next_today = e && day_of(e->start) == t.day;
  const uint8_t colour = busy ? BUSY_COLOUR : FREE_COLOUR;
  const Paint ink = cal(CAL_INK, colour);

  struct Key {
    std::string word;
    int end;
  };
  std::vector<Key> keys() const;
  std::string until() const;
  std::string after() const;
  void words(int x, int y, int w, int h) const;
  void progress(int x, int y, int w, int h) const;
  void book(const std::vector<Key> &keys, int x, int y, int w, int h) const;
  void day(int x, int w, int h) const;
};

// The keys that fit before the next meeting: a quarter, half an hour, an hour, and until that meeting itself where it
// is near.
inline std::vector<RoomSign::Key> RoomSign::keys() const {
  std::vector<Key> keys;
  if (this->busy || !this->o.book) return keys;
  const int now = this->t.at(), free_until = this->next_today ? this->e->start : (this->t.day + 1) * 1440;
  for (int minutes : {15, 30, 60})
    if (now + minutes <= free_until) keys.push_back({dur(this->wd, minutes), now + minutes});
  if (this->next_today && free_until - now < 120 && free_until - now > 15)
    keys.push_back({with(this->wd.until, this->wd.clock(free_until % 1440)), free_until});
  if (keys.size() > 3) keys.erase(keys.begin() + 2);
  return keys;
}

// How long the room stays as it is; nothing for one that is free all day.
inline std::string RoomSign::until() const {
  if (this->busy) return with(this->wd.until, at_time(this->wd, this->d, this->e->end, this->t.day, true));
  return this->next_today ? with(this->wd.until, this->wd.clock(this->e->start % 1440)) : "";
}

// The meeting that comes next today.
inline std::string RoomSign::after() const {
  const Event *next = this->next_today ? this->e : nullptr;
  if (this->busy) {
    next = this->s.next >= 0 ? &this->d.events[this->s.next] : nullptr;
    if (next && day_of(next->start) != this->t.day) next = nullptr;
  }
  return next ? with(this->wd.next, this->wd.clock(next->start % 1440)) + " · " + title_of(*next, this->wd) : "";
}

// The state in one word and until when, then what is on and what comes next where the room holds them. Too low for the
// first two, it says them in one line.
inline void RoomSign::words(int x, int y, int w, int h) const {
  const auto &m = this->p.m;
  struct Line {
    std::string words;
    Face face;
    int above;
  };
  const std::string state = this->busy ? this->wd.busy : this->wd.free, until = this->until();
  std::vector<Line> lines{{state, L(m, VALUE) ? VALUE : HEADLINE, 0}};
  if (!until.empty()) lines.push_back({until, large() ? HEADLINE : LABEL, 0});
  int need = 0;
  for (auto &line : lines) need += L(m, line.face);
  auto room_for = [&](const std::string &words, Face face, int above) {
    if (words.empty() || need + above + L(m, face) > h) return;
    lines.push_back({words, face, above});
    need += above + L(m, face);
  };
  if (this->busy) room_for(title_of(*this->e, this->wd), title_face(), P(8, 3));
  room_for(this->after(), meta_face(), P(10, 4));
  if (need > h) {
    this->p.text(x, y + std::max(0, (h - L(m, LABEL)) / 2), w, LABEL, this->ink,
                 until.empty() ? state : state + " · " + until);
    return;
  }
  y += (h - need) / 2;
  for (auto &line : lines) {
    y += line.above;
    this->p.text(x, y, w, line.face, this->ink, line.words);
    y += L(m, line.face);
  }
}

// How far the meeting is.
inline void RoomSign::progress(int x, int y, int w, int h) const {
  const int length = std::max(1, this->e->end - this->e->start),
            done = std::clamp(1000 * (this->t.at() - this->e->start) / length, 0, 1000);
  this->p.box(x, y, w, h, cal(CAL_TRACK, this->colour), h / 2);
  this->p.box(x, y, std::max(h, w * done / 1000), h, cal(CAL_KEY, this->colour), h / 2);
}

// The keys that book the room; two where three would cut a word.
inline void RoomSign::book(const std::vector<Key> &keys, int x, int y, int w, int h) const {
  const int gap = P(10, 5);
  int n = (int) keys.size(), key_w = (w - (n - 1) * gap) / n;
  for (auto &k : keys)
    if (this->p.m.width(CONTROL, k.word) + P(16, 8) > key_w && n > 2) {
      n = 2;
      key_w = (w - gap) / 2;
    }
  for (int i = 0; i < n; ++i, x += key_w + gap) {
    // A booking on its way: its key says so, the others rest, until the events come back with it.
    const bool going = this->o.booking == keys[i].end;
    pill(this->p, x, y, key_w, h, Paint{CARD}, going ? Paint{MUTED} : this->ink, CONTROL,
         going && !this->wd.booking.empty() ? this->wd.booking : keys[i].word);
    if (this->o.booking < 0) this->p.hit(x - gap / 2, y - P(8, 4), key_w + gap, h + P(16, 8), HIT_BOOK, keys[i].end);
  }
}

// The room's day beside the sign: every meeting of today, the past ones pale.
inline void RoomSign::day(int x, int w, int h) const {
  const auto &m = this->p.m;
  const Face head = large() ? HEADLINE : LABEL, small = meta_face();
  int y = P(18, 8);
  this->p.text(x, y, w, head, Paint{INK}, this->wd.today);
  y += L(m, head) + P(12, 6);
  int shown = 0, today = 0;
  for (auto &ev : this->d.events) today += day_of(ev.start) == this->t.day;
  for (size_t i = 0; i < this->d.events.size(); ++i) {
    const auto &ev = this->d.events[i];
    if (day_of(ev.start) != this->t.day) continue;
    if (y + event_row(m) + (shown + 1 < today ? L(m, small) + P(14, 6) : 0) > h) {
      this->p.text(x, y, w, small, Paint{MUTED}, with(this->wd.more, std::to_string(today - shown)));
      break;
    }
    event_line(this->p, x, y, w, this->d, ev, (int) i, this->wd, ev.end <= this->t.at());
    y += event_row(m) + P(14, 6);
    ++shown;
  }
  if (!today) this->p.text(x, y, w, small, Paint{MUTED}, this->wd.nothing);
}

inline void room(Pen &p, int w, int h, const Data &d, Moment t, const Options &o, const Words &wd,
                 const std::string &name) {
  const auto &m = p.m;
  const RoomSign sign{p, d, t, o, wd};
  const bool split = w >= ui::mm(120) && h >= ui::mm(50);
  const int sign_w = split ? w * 55 / 100 : w, pad = P(18, 8), x = pad, W = sign_w - 2 * pad, bottom = h - pad;
  p.box(0, 0, sign_w, h, cal(CAL_BLOCK, sign.colour), module_radius());
  p.text(x, pad, W * 2 / 3, SMALL, sign.ink, name);
  p.text(x + W * 2 / 3, pad, W / 3, SMALL, sign.ink, wd.clock(t.minute), RIGHT);
  // The foot: on a busy room the bar of the meeting; on a free one its keys, where a line of words still stands above
  // them.
  const int top = pad + L(m, SMALL) + P(4, 2), air = P(14, 6), bar_h = P(8, 5),
            key_h = std::max(ui::touch_min(), L(m, CONTROL) + P(18, 8));
  auto keys = sign.keys();
  if (bottom - key_h - air - top < L(m, LABEL)) keys.clear();
  const int foot = sign.busy ? bar_h : keys.empty() ? 0 : key_h;
  sign.words(x, top, W, bottom - foot - (foot ? air : 0) - top);
  if (sign.busy) {
    sign.progress(x, bottom - bar_h, W, bar_h);
    p.hit(0, 0, sign_w, h, HIT_EVENT, sign.s.now);
  } else if (!keys.empty()) sign.book(keys, x, bottom - key_h, W, key_h);
  if (split) sign.day(sign_w + pad, w - sign_w - pad, h);
}

// ---- The card on a page: it picks the richest view its room allows.
enum View : uint8_t { NOW_VIEW, UP_NEXT, AGENDA, COLUMNS, WEEK, DAY, BLOCKS, MONTH };
// A day's column holds a title of about fifteen characters, and is never less than a hand wide.
inline int column_min(const Measure &m) {
  return std::max(ui::mm(30), m.width(title_face(), std::string(15, 'n')) + 2 * module_pad() + P(16, 10));
}

inline View tile_view(const Measure &m, int w, int h) {
  const int hh = head_height(m), gap = P(12, 6);
  const bool wide = w * 10 >= h * 16;
  if (h - hh - gap > 0 && week_fits(m, w, h - hh - gap)) return WEEK;
  const int ncol = std::min(4, (w + gap) / (column_min(m) + gap));
  if (wide && ncol >= 3 && h - hh - gap >= up_next_min(m) + 2 * module_pad() + L(m, SMALL) + 2 * event_row(m))
    return COLUMNS;
  const int list_two = 2 * module_pad() + 2 * event_row(m) + row_gap();
  const bool side =
      wide && (w - gap) / 2 >= ui::mm(45) && h - hh - gap >= std::max(up_next_min(m) + P(20, 10), list_two);
  if (side || h - hh - gap >= up_next_min(m) + gap + list_two) return AGENDA;
  if (h - hh - gap >= up_next_min(m)) return UP_NEXT;
  return NOW_VIEW;
}

// The card's own edge around the content the plan draws in: its padding on each side and its corner radius.
struct Edge {
  int left = 0, top = 0, right = 0, bottom = 0, radius = 0;
};

inline View plan_tile(Scene &sc, const Measure &m, int w, int h, const Data &d, Moment t, const Options &o,
                      const Words &wd, const std::string &name, const Edge &edge = Edge{}) {
  sc.clear();
  Pen p{sc, m};
  const View v = tile_view(m, w, h);
  const HeadWords hw = head_words(d, t, o, wd, name);
  const int hh = head_height(m), gap = P(12, 6);
  const Status s = status(d, t, o);
  // "Free or busy": the head says it on every size (Free, Starts soon, Busy, and until when); else the name and the
  // day.
  const std::string head_first = o.busy_free ? hw.first : name;
  const std::string day_line = o.busy_free ? hw.second : long_day(wd, d, t.day);
  const int shown = s.now >= 0 ? -1 : s.next;
  // A room's sign on every card with room for its word; a single cell keeps the head (Free, Busy, until when).
  if (o.room && v != NOW_VIEW && h >= room_min(m)) {
    room(p, w, h, d, t, o, wd, name);
    return v;
  }
  switch (v) {
    case WEEK: {
      head(p, 0, 0, w, hh, hw.on, head_first, o.busy_free ? day_line : hw.on ? hw.first + " · " + hw.second : day_line);
      week(p, 0, hh + gap, w, h - hh - gap, d, t, wd, false, o);
      break;
    }
    case COLUMNS: {
      head(p, 0, 0, w, hh, hw.on, head_first, day_line);
      columns(p, 0, hh + gap, w, h - hh - gap, d, t, o, wd, std::min(4, (w + gap) / (column_min(m) + gap)));
      break;
    }
    case AGENDA: {
      head(p, 0, 0, w, hh, hw.on, head_first, day_line);
      const int y = hh + gap, H = h - y;
      const bool wide = w * 10 >= h * 16 && (w - gap) / 2 >= ui::mm(45);
      if (wide) {
        const int lw = (w - gap) / 2;
        up_next(p, 0, y, lw, H, d, t, o, wd);
        list(p, lw + gap, y, w - lw - gap, H, d, t, s, wd, large() ? 4 : 3, shown);
      } else {
        const int list_two = 2 * module_pad() + 2 * event_row(m) + row_gap();
        const int uh =
            std::max(up_next_min(m), std::min(H - gap - list_two, up_next_min(m) + L(m, large() ? VALUE : HEADLINE)));
        up_next(p, 0, y, w, uh, d, t, o, wd);
        list(p, 0, y + uh + gap, w, H - uh - gap, d, t, s, wd, large() ? 4 : 3, shown);
      }
      break;
    }
    case UP_NEXT: {
      head(p, 0, 0, w, hh, hw.on, head_first, day_line);
      up_next(p, 0, hh + gap, w, h - hh - gap, d, t, o, wd);
      break;
    }
    default: {
      // Now: the head alone, with a thin bar of how far the event has come when a little room is left.
      const int bar = P(6, 4), room = hh + P(14, 6) + bar;
      if (s.now >= 0 && h >= room) {
        const int y0 = (h - room) / 2;
        head(p, 0, y0, w, hh, hw.on, hw.first, hw.second, hw.brief);
        const auto &e = d.events[s.now];
        const int done = std::clamp(1000 * (t.at() - e.start) / std::max(1, e.end - e.start), 0, 1000),
                  by = y0 + hh + P(14, 6);
        p.box(0, by, w, bar, Paint{TRACK}, bar / 2);
        p.box(0, by, std::max(bar, w * done / 1000), bar, cal(CAL_KEY, e.cal), bar / 2);
      } else {
        head(p, 0, 0, w, h, hw.on, hw.first, hw.second, hw.brief);
        if (s.now >= 0 && edge.radius > 0) {
          // No room for the bar inside: the card's own bottom edge fills as the event goes, a strip of the card's shape
          // (its rounded corners too), in the event's colour.
          const auto &e = d.events[s.now];
          const int done = std::clamp(1000 * (t.at() - e.start) / std::max(1, e.end - e.start), 0, 1000);
          const int X = -edge.left, Y = -edge.top, W = w + edge.left + edge.right, H = h + edge.top + edge.bottom,
                    strip = P(4, 3);
          Box b;
          b.x = X;
          b.y = Y;
          b.w = W;
          b.h = H;
          b.radius = edge.radius;
          b.paint = cal(CAL_KEY, e.cal);
          b.cx = X;
          b.cy = Y + H - strip;
          b.cw = std::max(1, W * done / 1000);
          b.ch = strip;
          sc.boxes.push_back(b);
        }
      }
      break;
    }
  }
  return v;
}

// ---- The full screen.
struct Full {
  Scene fixed;        // the header, the day heads, the all-day rows: they stay while the hours scroll
  Scene scroll;       // the hours (week, a tall day) or a list taller than its room, in a scrolling box
  bool rows = false;  // the box scrolls a list (Up next, the day): another day starts at its top
  int sx = 0, sy = 0, sw = 0, sh = 0;  // the scrolling box; sh 0 when there is none
  int scroll_to = 0;                   // where it opens: an hour before now
  Scene overlay;                       // the view key's choice or an event's sheet
  View view = DAY;
  bool month_list = false;  // the month keeps the chosen day's events with it (a tap on a day stays in the month)
};

struct State {
  View view = UP_NEXT;  // the view on show
  bool chosen = false;  // the view key was used: the full screen keeps that view while it stays open
  int day = 0;          // the day the day view (and the month's list) shows, from today
  int week = 0;         // steps forward or back in the week view, each as many days as the glass shows
  int month = 0;        // months forward or back
  bool menu = false;    // the view key's choice is open
  int sheet = -1;       // the event whose sheet is open
  Detail detail;        // the rest of it, once the app answered
  uint8_t hidden = 0;   // calendars hidden on the glass from the view choice (bit n: calendar n), until it closes
};

// The views a glass takes: the week where it holds three days and six hours, else the day; the month on any glass.
inline View first_view(const Measure &m, int w, int h, const Options &o) {
  if (o.start_view == "up_next") return UP_NEXT;
  if (o.start_view == "day") return DAY;
  if (o.start_view == "month") return MONTH;
  const bool week_ok = week_fits(m, w, h, false);
  if (o.start_view == "week") return week_ok ? WEEK : BLOCKS;
  return week_ok ? WEEK : DAY;
}

inline int key_size(const Measure &m) { return std::max(ui::touch_min(), L(m, ICON) + P(14, 6)); }
struct HeaderPlace {
  int view_x = 0, view_w = 0, bottom = 0;
};

// The header: close, the name with the week or day under it, the view key, Today, back and forward. Narrow glass keeps
// close, the view key and Today. `steps`: the view has a day, week or month to step to; Up next has none, so no arrows.
inline HeaderPlace header(Pen &p, int width, int margin, const std::string &name, const std::string &second,
                          const std::string &view_word, const Words &wd, const std::string &period, bool steps) {
  const auto &m = p.m;
  const int d = key_size(m), y = margin;
  auto round_key = [&](int x, const char *g, HitKind k) {
    p.box(x, y, d, d, Paint{KEY}, d / 2);
    p.sc.texts.push_back({x, y + (d - L(m, ICON)) / 2, d, ICON, Paint{INK}, CENTRE, g});
    p.hit(x - P(4, 2), y - P(4, 2), d + P(8, 4), d + P(8, 4), k);
  };
  round_key(margin, GLYPH_CLOSE, HIT_CLOSE);
  const Face kf = SMALL, tf = large() ? HEADLINE : CONTROL;
  const int word_w = m.width(kf, wd.today_key) + P(28, 14), gw = L(m, ICON),
            vw = m.width(kf, view_word) + gw + P(30, 14), g = P(16, 8);
  const int tx = margin + d + P(14, 8);
  const bool arrows = steps && width - 2 * margin >= d + g + vw + g + 2 * d + word_w + 2 * g;
  auto view_x = [&](int today_w) { return width - margin - (arrows ? 2 * (d + P(8, 4)) : 0) - today_w - g - vw; };
  // Today in words where the name fits beside the keys; on narrow glass Today is a round key with the calendar icon, so
  // the name and the period under it keep their room (chosen from five drawings).
  const bool icon = m.width(tf, name) > view_x(word_w) - P(14, 8) - tx;
  const int today_w = icon ? d : word_w;
  int rx = width - margin;
  if (arrows) {
    rx -= d;
    round_key(rx, GLYPH_RIGHT, HIT_NEXT);
    rx -= P(8, 4);
  }
  rx -= today_w;
  if (icon) round_key(rx, GLYPH_CALENDAR, HIT_TODAY);
  else {
    p.box(rx, y, today_w, d, Paint{KEY}, d / 2);
    p.text(rx, y + (d - L(m, kf)) / 2, today_w, kf, Paint{INK}, wd.today_key, CENTRE);
    p.hit(rx, y - P(4, 2), today_w, d + P(8, 4), HIT_TODAY);
  }
  if (arrows) round_key(rx - P(8, 4) - d, GLYPH_LEFT, HIT_PREV);
  const int vx = view_x(today_w);
  p.box(vx, y, vw, d, Paint{KEY}, d / 2);
  p.text(vx + P(16, 8), y + (d - L(m, kf)) / 2, vw - gw - P(16, 8), kf, Paint{INK}, view_word);
  p.sc.texts.push_back({vx + vw - gw - P(10, 4), y + (d - L(m, ICON)) / 2, gw, ICON, Paint{INK}, CENTRE, GLYPH_MENU});
  p.hit(vx, y - P(4, 2), vw, d + P(8, 4), HIT_VIEW_KEY);
  const int tw = vx - P(14, 8) - tx, th = L(m, tf) + L(m, SMALL);
  p.text(tx, y + (d - th) / 2, tw, tf, Paint{INK}, name);
  // Narrow glass names the period short ("14 – 20 Oct"); wide glass has room for the long form.
  const bool short_line = !period.empty() && (icon || m.width(SMALL, second) > tw);
  p.text(tx, y + (d - th) / 2 + L(m, tf), tw, SMALL, Paint{MUTED},
         whole_words(m, SMALL, short_line ? period : second, tw));
  return {vx, vw, y + d};
}

// The day: a strip of the week's days with a dot per calendar busy that day; under it the chosen day, as blocks in
// their colours (the Watch's list), earlier events of today folded into one line, or on tall glass as a timeline.
inline int strip_height(const Measure &m) { return L(m, SMALL) + L(m, num_face()) + P(6, 3) + P(8, 4) + P(10, 4); }
inline void day_strip(Pen &p, int x, int y, int w, const Data &d, Moment t, const Words &wd, int sel, int d0) {
  const auto &m = p.m;
  const Face num = num_face();
  const int cw = w / 7, dot = P(8, 4), sh = strip_height(m);
  for (int k = 0; k < 7; ++k) {
    const int day = d0 + k, cx = x + k * cw;
    const Date dt = date_of(d, day);
    const bool weekend = dt.weekday >= 5;
    if (day == sel) p.box(cx + P(2, 1), y, cw - P(4, 2), sh, Paint{TRACK}, P(12, 6));
    p.hit(cx, y, cw, sh, HIT_DAY, day);
    p.text(cx, y + P(4, 2), cw, SMALL, Paint{weekend ? SUBTLE : MUTED}, wd.days[dt.weekday], CENTRE);
    const int ny = y + P(4, 2) + L(m, SMALL);
    const std::string ds = std::to_string(dt.day);
    if (day == t.day) {
      const int c = L(m, num) + P(2, 0), cwid = std::max(c, m.width(num, ds) + P(10, 6));
      p.box(cx + (cw - cwid) / 2, ny, cwid, c, Paint{NOW}, c / 2);
      p.text(cx + (cw - cwid) / 2, ny + (c - L(m, num)) / 2, cwid, num, Paint{ON_NOW}, ds, CENTRE);
    } else p.text(cx, ny, cw, num, Paint{weekend ? SUBTLE : INK}, ds, CENTRE);
    std::vector<uint8_t> cals;
    for (auto &e : d.events)
      if (on_day(e, day) && std::find(cals.begin(), cals.end(), e.cal) == cals.end()) cals.push_back(e.cal);
    if (cals.size() > 4) cals.resize(4);
    const int n = (int) cals.size(), dw = n * dot + std::max(0, n - 1) * P(4, 2), dx = cx + (cw - dw) / 2,
              dy = ny + L(m, num) + P(6, 3);
    for (int k2 = 0; k2 < n; ++k2) p.box(dx + k2 * (dot + P(4, 2)), dy, dot, dot, cal(CAL_KEY, cals[k2]), dot / 2);
  }
}

// The day's events as blocks. Returns their height, which `h` ENDLESS leaves free (the day view, which scrolls).
inline int day_list(Pen &p, int x, int y, int w, int h, const Data &d, Moment t, const Status &s, const Words &wd,
                    int sel) {
  const auto &m = p.m;
  const int T = t.at(), mp = P(10, 5), bottom = y + h;
  const Face mf = meta_face(), tf = title_face();
  std::vector<int> day;
  int earlier = 0;
  for (size_t i = 0; i < d.events.size(); ++i) {
    const auto &e = d.events[i];
    if (!on_day(e, sel)) continue;
    if (sel == t.day && !all_day(e) && e.end <= T) {
      ++earlier;
      continue;
    }
    day.push_back((int) i);
  }
  std::stable_sort(day.begin(), day.end(), [&](int a, int b) {
    const auto &x1 = d.events[a], &y1 = d.events[b];
    if (all_day(x1) != all_day(y1)) return all_day(x1);
    return x1.start < y1.start;
  });
  int yy = y;
  if (earlier) {
    p.text(x + P(4, 2), yy, w - P(4, 2), mf, Paint{MUTED}, with(wd.earlier, std::to_string(earlier)));
    yy += L(m, mf) + P(8, 4);
  }
  if (day.empty()) {
    p.text(x + P(4, 2), yy, w - P(4, 2), mf, Paint{MUTED}, wd.nothing);
    return yy + L(m, mf) - y;
  }
  const int bh = L(m, tf) + P(2, 1) + L(m, mf) + 2 * mp, ah = L(m, tf) + 2 * P(6, 3);
  for (size_t k = 0; k < day.size(); ++k) {
    const auto &e = d.events[day[k]];
    const int h1 = all_day(e) ? ah : bh, left = (int) day.size() - (int) k - 1;
    if (yy + h1 > bottom || (left > 0 && yy + h1 + P(8, 4) + L(m, mf) > bottom)) {
      p.text(x + P(4, 2), std::min(yy, bottom - L(m, mf)), w - P(4, 2), mf, Paint{MUTED},
             with(wd.more, std::to_string((int) day.size() - (int) k)));
      return h;
    }
    const bool running = day[k] == s.now, past = sel == t.day && !all_day(e) && e.end <= T;
    event_block(p, x, yy, w, h1, e, past, P(12, 6));
    const int bar = P(4, 3);
    p.box(x + mp, yy + mp / 2 + P(2, 1), bar, h1 - mp - P(4, 2), cal(CAL_KEY, e.cal), bar / 2);
    p.hit(x, yy, w, h1, HIT_EVENT, day[k]);
    const int tx = x + mp + bar + P(10, 6), W = x + w - mp - tx;
    const Paint ink = cal(past ? CAL_INK_PAST : CAL_INK, e.cal);
    if (all_day(e)) {
      p.text(tx, yy + (h1 - L(m, tf)) / 2, W, tf, ink, title_of(e, wd));
      yy += h1 + P(8, 4);
      continue;
    }
    p.text(tx, yy + mp, W, tf, ink, title_of(e, wd));
    const std::string right = running ? left_of(wd, d, e, t) : "";
    const int rw = right.empty() ? 0 : m.width(mf, right) + 2;
    const std::string meta = span_of(wd, d, e) + (e.place.empty() ? "" : " · " + e.place);
    p.text(tx, yy + mp + L(m, tf) + P(2, 1), W - rw - (rw ? P(8, 4) : 0), mf, ink, meta);
    if (rw) p.text(tx + W - rw, yy + mp + L(m, tf) + P(2, 1), rw, mf, ink, right, RIGHT);
    yy += h1 + P(8, 4);
  }
  return yy - P(8, 4) - y;
}

// A tapped event: a sheet over the view with everything Home Assistant knows of it.
inline void sheet(Pen &p, int width, int height, int margin, const Data &d, Moment t, const Words &wd, int index,
                  const Detail &more = Detail{}) {
  const auto &m = p.m;
  if (index < 0 || index >= (int) d.events.size()) return;
  // The app's answer takes the place of the short title and place, and brings this event's own notes.
  Event e = d.events[index];
  const bool answered = more.of(e);
  if (answered && !(e.flags & PRIVATE)) {
    if (!more.title.empty()) e.title = more.title;
    e.place = more.place;
  }
  p.box(0, 0, width, height, Paint{SCRIM}, 0, 128);
  p.hit(0, 0, width, height, HIT_SCRIM);
  const int w = std::min(width - 2 * margin, ui::mm(95)), pad = P(20, 10);
  const Face tf = large() ? HEADLINE : CONTROL, mf = meta_face();
  // An event's own notes (the app's answer) take a few lines more than the short notes of the event of the moment.
  const int k = key_size(m), most_notes = answered ? (large() ? 6 : 4) : (large() ? 3 : 2), iw = L(m, ICON) + P(10, 4);
  const Status s = status(d, t, Options{});
  const std::string &note = answered ? more.notes : d.notes;
  const bool has_note = !note.empty() && (answered || index == (s.now >= 0 ? s.now : s.next));
  // The title on up to two lines (the whole of it is why the sheet was opened), the notes on the lines they take: the
  // sheet is as tall as what it holds.
  const int W0 = w - 2 * pad, tw = W0 - m.circle - P(10, 12) - k - P(10, 4);
  const std::string title = title_of(e, wd);
  const int title_lines = std::max(1, (int) wrap(m, LABEL, title, tw, 2).size());
  const int lines_note =
      has_note ? std::max(1, std::min(most_notes, (int) wrap(m, mf, note, W0 - iw, most_notes).size())) : 0;
  const int th = title_lines * L(m, LABEL) + head_gap() + L(m, SMALL), hh = std::max({k, m.circle, th});
  const int H = 2 * pad + hh + P(16, 6) + L(m, tf) + L(m, mf) + P(12, 4) + (e.place.empty() ? 0 : L(m, mf) + P(12, 4)) +
                lines_note * L(m, mf);
  const int h = std::min(H, height - 2 * margin), x = (width - w) / 2, y = std::max(margin, (height - h) / 2);
  p.framed(x, y, w, h, Paint{RAISED}, Paint{RAISED_LINE}, P(22, 14));
  p.hit(x, y, w, h, HIT_SHEET);
  int yy = y + pad;
  const int W = w - 2 * pad;
  const int circle = std::min(m.circle, hh);
  p.box(x + pad, yy + (hh - circle) / 2, circle, circle, cal(CAL_BLOCK, e.cal), circle / 2);
  const Face g = circle >= P(40, 28) ? TILE_ICON : ICON;
  p.sc.texts.push_back({x + pad, yy + (hh - L(m, g)) / 2, circle, g, cal(CAL_KEY, e.cal), CENTRE, GLYPH_CALENDAR});
  const int tx = x + pad + circle + P(10, 12);
  p.para(tx, yy + (hh - th) / 2, tw, LABEL, Paint{INK}, title, title_lines);
  p.text(tx, yy + (hh - th) / 2 + title_lines * L(m, LABEL) + head_gap(), tw, SMALL, Paint{MUTED},
         e.cal < d.names.size() ? d.names[e.cal] : "");
  const int kx = x + pad + W - k;
  p.box(kx, yy + (hh - k) / 2, k, k, Paint{KEY}, k / 2);
  p.sc.texts.push_back({kx, yy + (hh - k) / 2 + (k - L(m, ICON)) / 2, k, ICON, Paint{INK}, CENTRE, GLYPH_CLOSE});
  p.hit(kx - P(4, 2), yy + (hh - k) / 2 - P(4, 2), k + P(8, 4), k + P(8, 4), HIT_CLOSE);
  yy += hh + P(16, 6);
  const int day = day_of(e.start);
  p.sc.texts.push_back({x + pad, yy + (L(m, tf) - L(m, ICON)) / 2, iw, ICON, Paint{MUTED}, LEFT, GLYPH_CLOCK});
  p.text(x + pad + iw, yy, W - iw, tf, Paint{INK}, long_day(wd, d, day));
  yy += L(m, tf);
  const bool running = !all_day(e) && e.start <= t.at() && t.at() < e.end;
  p.text(x + pad + iw, yy, W - iw, mf, Paint{MUTED},
         (all_day(e) ? wd.all_day : span_of(wd, d, e)) + (running ? " · " + left_of(wd, d, e, t) : ""));
  yy += L(m, mf) + P(12, 4);
  if (!e.place.empty()) {
    p.sc.texts.push_back({x + pad, yy + (L(m, mf) - L(m, ICON)) / 2, iw, ICON, Paint{MUTED}, LEFT, GLYPH_PLACE});
    p.text(x + pad + iw, yy, W - iw, mf, Paint{INK}, e.place);
    yy += L(m, mf) + P(12, 4);
  }
  if (has_note && yy < y + h - pad)
    p.para(x + pad + iw, yy, W - iw, mf, Paint{MUTED}, note,
           std::min(lines_note, (y + h - pad - yy) / std::max(1, L(m, mf))));
}

// The view key's choice: four views, the one on show ticked, in a sheet under the key.
// The view key's choice: the four views, and under them the card's calendars when it has more than one, a tap showing
// or hiding one while the full screen stays open (only where the glass has room for the row).
inline void choice(Pen &p, int width, int height, int margin, const HeaderPlace &hp, View on, const Words &wd,
                   const Data &d, uint8_t hidden, const std::string &week_word) {
  const auto &m = p.m;
  p.box(0, hp.bottom + P(6, 3), width, height - hp.bottom - P(6, 3), Paint{SCRIM}, 0, 76);
  p.hit(0, 0, width, height, HIT_SCRIM);
  const Face tf = title_face(), mf = meta_face();
  const int w = std::min(width - 2 * margin, std::max(ui::mm(70), hp.view_w * 3));
  const int chip_h = std::max(ui::touch_min(), L(m, CONTROL) + P(16, 8)), caption = L(m, SMALL) + P(12, 6);
  const View views[] = {UP_NEXT, DAY, WEEK, MONTH};
  constexpr int VIEWS = sizeof views / sizeof views[0];
  // Every view keeps its row: on glass too low for four full ones (a CYD lying down) the rows give up their air, and
  // their second line where even that does not fit.
  const int room = height - hp.bottom - P(8, 4) - margin, two = L(m, tf) + L(m, mf);
  const int rh = std::min(two + 2 * P(12, 6), (room - 2 * P(8, 4)) / VIEWS), views_h = VIEWS * rh + 2 * P(8, 4);
  const int words_w = w - 2 * P(20, 10) - L(m, ICON);
  // The second lines stand under all four or under none: a sentence cut in half explains nothing.
  bool notes = rh >= two;
  for (auto &note : wd.view_notes) notes = notes && m.width(mf, note) <= words_w;
  const int air = (rh - (notes ? two : L(m, tf))) / 2;
  const int calendars_h = caption + chip_h + P(14, 6);
  const bool chips = d.names.size() > 1 && views_h + calendars_h <= room;
  const int sheet_h = std::min(views_h + (chips ? calendars_h : 0), room);
  const int x = std::clamp(hp.view_x + hp.view_w - w, margin, width - margin - w), y = hp.bottom + P(8, 4);
  p.framed(x, y, w, sheet_h, Paint{RAISED}, Paint{RAISED_LINE}, P(18, 10));
  p.hit(x, y, w, sheet_h, HIT_SHEET);
  for (int i = 0; i < VIEWS; ++i) {
    const int ry = y + P(8, 4) + i * rh;
    const bool chosen = views[i] == on || (views[i] == WEEK && on == BLOCKS);
    if (chosen) p.box(x + P(8, 4), ry, w - 2 * P(8, 4), rh, Paint{ACCENT_TINT}, P(12, 6));
    const int ix = P(20, 10), cw = L(m, ICON);
    p.text(x + ix, ry + air, w - 2 * ix - cw, tf, Paint{INK}, views[i] == WEEK ? week_word : wd.views[i]);
    if (notes) p.text(x + ix, ry + air + L(m, tf), w - 2 * ix - cw, mf, Paint{MUTED}, wd.view_notes[i]);
    if (chosen)
      p.sc.texts.push_back({x + w - ix - cw, ry + (rh - L(m, ICON)) / 2, cw, ICON, Paint{ACCENT}, CENTRE, GLYPH_CHECK});
    p.hit(x, ry, w, rh, HIT_VIEW, (int) views[i]);
  }
  if (!chips) return;
  const int ix = P(20, 10), dot = P(12, 7);
  int yy = y + views_h - P(8, 4) + P(2, 1);
  p.text(x + ix, yy, w - 2 * ix, SMALL, Paint{MUTED}, wd.calendars);
  yy += caption;
  int cx = x + ix, row = 0;
  for (size_t c = 0; c < d.names.size() && c < 8; ++c) {
    const bool shown = !(hidden & (1u << c));
    const int tw = std::min(m.width(CONTROL, d.names[c]), w / 2), chip_w = dot + P(10, 5) + tw + P(32, 16);
    if (cx + chip_w > x + w - ix) {
      if (row) break;
      ++row;
      cx = x + ix;
      yy += chip_h + P(8, 4);
      if (yy + chip_h > y + sheet_h) break;
    }
    if (shown) p.box(cx, yy, chip_w, chip_h, cal(CAL_BLOCK, (uint8_t) c), chip_h / 2);
    else p.framed(cx, yy, chip_w, chip_h, Paint{RAISED}, Paint{GRID}, chip_h / 2, P(2, 1));
    p.box(cx + P(16, 8), yy + (chip_h - dot) / 2, dot, dot, shown ? cal(CAL_KEY, (uint8_t) c) : Paint{SUBTLE}, dot / 2);
    p.text(cx + P(16, 8) + dot + P(10, 5), yy + (chip_h - L(m, CONTROL)) / 2, tw + 2, CONTROL,
           shown ? cal(CAL_INK, (uint8_t) c) : Paint{MUTED}, d.names[c]);
    p.hit(cx, yy, chip_w, chip_h, HIT_CALENDAR, (int) c);
    cx += chip_w + P(10, 5);
  }
}

inline const char *view_word(const Words &wd, View v) {
  return (v == UP_NEXT ? wd.views[0] : v == DAY ? wd.views[1] : v == MONTH ? wd.views[3] : wd.views[2]).c_str();
}

// The calendars the view choice left on: the others leave the plan, their events and their dots in the month.
inline Data without_hidden(const Data &all, uint32_t hidden) {
  Data d = all;
  d.events.clear();
  for (auto &e : all.events)
    if (!(hidden & (1u << std::min<int>(e.cal, 7)))) d.events.push_back(e);
  for (auto &mask : d.glance) mask &= uint8_t(~hidden);
  return d;
}

struct Month {
  int month, year;  // month 0 to 11
};

// The month `offset` months from the one `date` is in.
inline Month month_from(const Date &date, int offset) {
  const int m = date.month - 1 + offset, years = m >= 0 ? m / 12 : -((11 - m) / 12);
  return {m - 12 * years, date.year + years};
}

// The words over a view: the line under the calendar's name, and the period on show, short: "18 – 24 Oct", "Sun 18
// Oct", "October 2026".
struct Heading {
  std::string line, period;
};

inline Heading heading(const Data &d, const Words &wd, View v, Moment t, const State &st, int first, int days) {
  const auto month_short = [&](int month) {
    return wd.months_short[month - 1].empty() ? wd.months[month - 1] : wd.months_short[month - 1];
  };
  const auto with_year = [](const std::string &month, int year) { return month + " " + std::to_string(year); };
  const auto with_day = [](int day, const std::string &month) { return std::to_string(day) + " " + month; };
  if (v == WEEK || v == BLOCKS) {
    const Date a = date_of(d, first), z = date_of(d, first + days - 1);
    const std::string from = a.month == z.month ? std::to_string(a.day) : with_day(a.day, month_short(a.month));
    return {with_year(wd.months[a.month - 1], a.year), from + " – " + with_day(z.day, month_short(z.month))};
  }
  if (v == MONTH) {
    const Month m = month_from(date_of(d, t.day), st.month);
    return {with_year(wd.months[m.month], m.year), with_year(month_short(m.month + 1), m.year)};
  }
  const int day = v == DAY ? st.day : t.day;
  const Date date = date_of(d, day);
  return {long_day(wd, d, day), wd.days[date.weekday] + " " + with_day(date.day, month_short(date.month))};
}

// The full screen while it is planned: what it knows, and the room under its head.
struct FullPlan {
  Full &f;
  const Measure &m;
  const Data &d;
  Moment t;
  const Options &o;
  const Words &wd;
  const State &st;
  const Status now;
  const int x, y, w, h;
  Pen p{f.fixed, m};

  int bottom() const { return y + h; }

  // A list from `top` down that scrolls when it is taller than its room (GitHub #589). `plan` draws it from 0, 0 and
  // returns its height; true when it scrolls, else the caller draws it in its room, which it fills.
  template <typename Plan>
  bool rolls(int top, Plan plan) {
    Pen sp{f.scroll, m};
    const int tall = plan(sp), room = bottom() - top;
    if (tall <= room) {
      f.scroll.clear();
      return false;
    }
    f.sx = x;
    f.sy = top;
    f.sw = w;
    // Down to the glass's edge, so a row slides off it instead of ending above a strip of nothing; the last row still
    // comes to rest a margin above the edge.
    f.sh = room + x;
    f.scroll.height = tall + x;
    f.rows = true;
    return true;
  }

  // The most rows Up next scrolls through: more would cost a board without PSRAM its memory, and the last line says
  // how many there are.
  static constexpr int UP_NEXT_ROWS = 24;
  void next_up() {
    const int least = up_next_min(m), up = std::max(least, std::min(h / 2, least + 2 * L(m, VALUE)));
    const int list_y = up + P(12, 6), shown = now.now >= 0 ? -1 : now.next;
    if (rolls(y, [&](Pen &sp) {
          up_next(sp, 0, 0, w, up, d, t, o, wd);
          return list_y + list(sp, 0, list_y, w, ENDLESS, d, t, now, wd, UP_NEXT_ROWS, shown);
        }))
      return;
    up_next(p, x, y, w, up, d, t, o, wd);
    list(p, x, y + list_y, w, h - list_y, d, t, now, wd, UP_NEXT_ROWS, shown);
  }

  // The hours of `ws`, scrolling in the room from `top` down; it opens at `open`, the hour before what is of interest.
  void hours(const WeekShape &ws, int top, int open) {
    f.sx = x;
    f.sy = top;
    f.sw = w;
    f.sh = bottom() - top;
    Pen sp{f.scroll, m};
    const int edge = L(m, SMALL);
    week_grid(sp, 0, edge, ws, d, t, wd, false, 0, 0);
    f.scroll.height = edge + (ws.h1 - ws.h0) * ws.hour_h + edge;
    f.scroll_to = std::clamp((open - ws.h0) * ws.hour_h, 0, std::max(0, f.scroll.height - f.sh));
  }
  int opening_hour(bool today) const { return today ? t.minute / 60 - 1 : 7; }

  // Tall glass (standing up): the day as a scrolling timeline, hours down.
  void day_hours(int top) {
    WeekShape ws;
    ws.days = 1;
    ws.d0 = st.day;
    ws.gw = gutter(m, &wd);
    ws.cw = w - ws.gw;
    ws.h0 = 0;
    ws.h1 = 24;
    const int all_day = all_day_rows(p, x, top, ws, d, wd);
    ws.hour_h = std::max(hour_pref(m), (bottom() - top - all_day) / 12);
    hours(ws, top + all_day, opening_hour(st.day == t.day));
  }

  // The week: the heads and all-day rows stay, the hours scroll.
  void week(int first, int days) {
    WeekShape ws;
    ws.days = days;
    ws.d0 = first;
    ws.gw = gutter(m, &wd);
    ws.cw = (w - ws.gw) / days;
    int top = y + week_heads(p, x, y, ws, d, t, wd);
    top += all_day_rows(p, x, top, ws, d, wd);
    const bool chosen = o.hours_to > o.hours_from;
    ws.h0 = chosen ? o.hours_from : 0;
    ws.h1 = chosen ? o.hours_to : 24;
    // Generous rows: about eleven hours on the glass, never less than a half-hour event needs for its title.
    ws.hour_h = std::max(hour_pref(m), (bottom() - top) / std::min(11, ws.h1 - ws.h0));
    hours(ws, top, opening_hour(t.day >= first && t.day < first + days));
  }

  // The Watch's week on small glass: seven narrow days of colour without words, the hours every three, no scroll.
  void week_of_blocks(int first) {
    WeekShape ws;
    ws.bare = true;
    ws.days = 7;
    ws.d0 = first;
    ws.gw = m.width(SMALL, "00") + P(10, 6);
    ws.cw = (w - ws.gw) / ws.days;
    const int edge = L(m, SMALL) / 2, top = y + week_heads(p, x, y, ws, d, t, wd) + edge;
    WeekShape probe = ws;
    hours_of(probe, d, t, 0);
    ws.h0 = probe.h0;
    ws.h1 = probe.h1;
    ws.hour_h = std::max(1, (bottom() - top - P(4, 2)) / std::max(1, ws.h1 - ws.h0));
    week_grid(p, x, top, ws, d, t, wd, false, 0, 0);
  }

  // The strip of days runs from today, a week at a time, as the week does; under it the day as a list. On tall glass a
  // list would leave half the glass empty: there the hours stand under each other.
  void day() {
    const int week0 = week_start(d, t, o), off = st.day - week0;
    day_strip(p, x, y, w, d, t, wd, st.day, week0 + 7 * (off >= 0 ? off / 7 : -((6 - off) / 7)));
    const int top = y + strip_height(m) + P(12, 6), room = bottom() - top;
    if (room / hour_pref(m) >= 12) return day_hours(top);
    if (rolls(top, [&](Pen &sp) { return day_list(sp, 0, 0, w, ENDLESS, d, t, now, wd, st.day); })) return;
    day_list(p, x, top, w, room, d, t, now, wd, st.day);
  }
};

// Plans the whole full screen for a state; returns the view drawn (a week the glass cannot hold becomes the Watch's
// week without words; a day on tall glass becomes a scrolling timeline).
inline View plan_full(Full &f, const Measure &m, int width, int height, int margin, const Data &all, Moment t,
                      const Options &o, const Words &wd, const std::string &name, const State &st) {
  Data kept;
  if (st.hidden) kept = without_hidden(all, st.hidden);
  const Data &d = st.hidden ? kept : all;
  f.fixed.clear();
  f.scroll.clear();
  f.overlay.clear();
  f.sh = 0;
  f.scroll_to = 0;
  f.rows = false;
  f.month_list = false;
  const int y = margin + key_size(m) + P(12, 6), w = width - 2 * margin, h = height - y - margin;
  FullPlan plan{f, m, d, t, o, wd, st, status(d, t, o), margin, y, w, h};

  View v = st.view;
  const bool week_ok = week_fits(m, w, h, false);
  if (v == WEEK && !week_ok) v = BLOCKS;
  // The week moves by the days it shows: three days on narrow glass, so forward shows the next three, none skipped.
  const int fits = fit_days(m, w), days = v == BLOCKS ? 7 : fits, first = week_start(d, t, o) + days * st.week;
  // Fewer days than a week are named by their count, "3 days", as Google's calendar does; the key and its choice agree.
  const std::string week_word = week_ok && fits < 7 ? with(wd.days_view, std::to_string(fits)) : wd.views[2];
  const std::string word = v == WEEK ? week_word : view_word(wd, v);
  const Heading words = heading(d, wd, v, t, st, first, days);
  const HeaderPlace head = header(plan.p, width, margin, name, words.line, word, wd, words.period, v != UP_NEXT);

  if (v == UP_NEXT) plan.next_up();
  else if (v == DAY) plan.day();
  else if (v == MONTH) f.month_list = month(plan.p, margin, y, w, h, d, t, wd, st.day, st.month, o.week_numbers);
  else if (v == BLOCKS) plan.week_of_blocks(first);
  else plan.week(first, days);

  Pen over{f.overlay, m};
  if (st.menu) choice(over, width, height, margin, head, v, wd, all, st.hidden, week_word);
  else if (st.sheet >= 0) sheet(over, width, height, margin, d, t, wd, st.sheet, st.detail);
  f.view = v;
  return v;
}

}  // namespace calendar_card
