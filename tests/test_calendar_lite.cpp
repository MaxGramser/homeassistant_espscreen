// clang++ -std=c++17 -Wall -Wextra -Werror -I. tests/test_calendar_lite.cpp -o /tmp/test_calendar_lite && /tmp/test_calendar_lite
// The calendar card on a lite screen (a board with 4 MB of flash, docs/MODULES.md): without module calendar_grid the
// card climbs its ladder up to the agenda however much room it gets, and its full screen has Up next and the day's list
// alone, whatever view the tile asks to open on or a tap chose. tests/test_calendar_card.cpp holds the full card.
#include "../components/smart_display/calendar_card.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <string>

#ifdef SD_MOD_CALENDAR_GRID
#error "this test is the lite screen's card"
#endif

using namespace calendar_card;

static int line(int size) { return (int) std::lround(size * 1.172); }
static int wide(const std::string &s, int size) { return (int) std::lround(s.size() * 0.56 * size); }
// The CYD's faces (compact look): label, sublabel, sublabel_big, headline, watch_value, clock_digits, icon mini, icon.
static const int SIZES[FACES] = {11, 11, 14, 18, 22, 24, 18, 28};
static Measure measure() {
  Measure m;
  for (int f = 0; f < FACES; ++f) m.line[f] = line(SIZES[f]);
  m.width = [](Face f, const std::string &s) { return wide(s, SIZES[f]); };
  m.circle = 36;
  return m;
}
static Words words() {
  Words w;
  w.free = "Free"; w.busy = "Busy"; w.starts_soon = "Starts soon"; w.private_title = "Busy"; w.all_day = "All day";
  w.today = "Today"; w.tomorrow = "Tomorrow"; w.nothing = "Nothing planned"; w.nothing_more = "Nothing else this week";
  w.until = "Until {x}"; w.next = "Next {x}"; w.left = "{x} left"; w.in = "in {x}"; w.more = "{x} more";
  w.earlier = "{x} earlier"; w.later = "{x} later"; w.week = "Week {x}"; w.more_week = "{x} more this week"; w.days_view = "{x} days";
  w.days = {"Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};
  w.days_long = {"Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday"};
  w.letters = {"Mo", "Tu", "We", "Th", "Fr", "Sa", "Su"};
  w.months = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
  w.views = {"Up next", "Day", "Week", "Month"};
  w.view_notes = {"What runs now", "One day", "Days side by side", "A glance at the month"};
  w.today_key = "Today";
  w.clock = [](int m) { char b[8]; snprintf(b, sizeof b, "%02d:%02d", m / 60 % 24, m % 60); return std::string(b); };
  return w;
}
static Data demo() {
  Data d;
  d.year = 2026; d.month = 12; d.day = 9; d.weekday = 2;
  d.colors = {0x4269D0, 0xF4BD4A}; d.names = {"Home", "Work"}; d.from = 0; d.to = 7;
  auto ev = [&](int day, int a, int b, const char *t, uint8_t c) {
    Event e; e.start = day * 1440 + a; e.end = day * 1440 + b; e.title = t; e.cal = c; d.events.push_back(e);
  };
  ev(0, 540, 600, "Stand-up", 1); ev(0, 780, 840, "Dentist", 0); ev(1, 600, 660, "Groceries", 0); ev(3, 900, 960, "Football", 0);
  return d;
}

int main() {
  const Measure m = measure();
  const Words wd = words();
  const Data d = demo();
  const Moment t{0, 570};
  // The card: never the columns or the week, however wide and tall; the agenda where the full card would show a week.
  for (int w : {140, 300, 600, 1200})
    for (int h : {50, 120, 240, 480, 800}) {
      const View v = tile_view(m, w, h);
      assert(v == NOW_VIEW || v == UP_NEXT || v == AGENDA);
      Scene sc;
      Options o;
      plan_tile(sc, m, w, h, d, t, o, wd, "Home");
    }
  assert(tile_view(m, 1200, 800) == AGENDA);
  // The full screen opens on the day whatever the tile asks for, and a week or a month asked for draws the day.
  Options o;
  for (const char *start : {"", "week", "month", "day"}) {
    o.start_view = start;
    assert(first_view(m, 320, 240, o) == DAY);
  }
  o.start_view = "up_next";
  assert(first_view(m, 320, 240, o) == UP_NEXT);
  for (View asked : {WEEK, BLOCKS, MONTH, COLUMNS, DAY}) {
    Full f;
    State st;
    st.view = asked;
    assert(plan_full(f, m, 320, 240, 8, d, t, Options{}, wd, "Home", st) == DAY);
    assert(f.sh == 0);  // a day's list, no scrolling hours
  }
  // The view key's choice offers Up next and Day alone.
  Full f;
  State st;
  st.menu = true;
  plan_full(f, m, 320, 240, 8, d, t, Options{}, wd, "Home", st);
  int views = 0;
  for (auto &hit : f.overlay.hits)
    if (hit.kind == HIT_VIEW) { assert(hit.arg == UP_NEXT || hit.arg == DAY); ++views; }
  assert(views == 2);
  puts("calendar lite: ok");
  return 0;
}
