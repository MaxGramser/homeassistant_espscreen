// c++ -std=c++17 -Wall -Wextra -pedantic tests/test_clock_page.cpp -o /tmp/test_clock_page && /tmp/test_clock_page
// The clock tile's own page (module clock_page): the calendar facts, how far the day, week, month and year have come,
// the moon, the next change of the clock, and what each of its pages holds.
#include "../components/smart_display/clock_page.h"
#include <cassert>
#include <cmath>
#include <cstring>

using namespace clock_page;

// Amsterdam's offset: CET, and CEST from the last Sunday of March 01:00 UTC to the last Sunday of October 01:00 UTC.
static int64_t last_sunday(int y, int m) {
  int64_t d = days_from_civil(y, m, days_in_month(y, m));
  while (iso_weekday(d) != 7) --d;
  return d * 86400 + 3600;
}
static int32_t amsterdam(int64_t t) {
  const int y = civil_from_days((t + 3600) / 86400).year;
  return t >= last_sunday(y, 3) && t < last_sunday(y, 10) ? 7200 : 3600;
}

int main() {
  // The calendar round trip, and a few known days.
  assert(days_from_civil(1970, 1, 1) == 0);
  for (int64_t d = -800000; d < 800000; d += 997) { const auto c = civil_from_days(d); assert(days_from_civil(c.year, c.month, c.day) == d); }
  assert(iso_weekday(days_from_civil(2026, 12, 18)) == 5);  // a Friday
  assert(leap(2024) && !leap(2026) && !leap(1900) && leap(2000));
  assert(next_leap(2026) == 2028 && next_leap(2028) == 2032);

  // ISO weeks: 2026 starts on a Thursday and has 53; 1 January 2027 is in its week 53; 29 December 2025 is week 1 of 2026.
  assert(iso_weeks(2026) == 53 && iso_weeks(2025) == 52 && iso_weeks(2020) == 53);
  int w, y;
  iso_week(2026, 12, 18, w, y); assert(w == 51 && y == 2026);
  iso_week(2027, 1, 1, w, y); assert(w == 53 && y == 2026);
  iso_week(2025, 12, 29, w, y); assert(w == 1 && y == 2026);

  // The page's own moment: Friday 18 December 2026, 10:08:36 in Amsterdam (09:08:36 UTC).
  const int64_t now = 1797584916;
  const Facts f = facts(moment(now, amsterdam(now)));
  assert(f.year == 2026 && f.month == 12 && f.day == 18 && f.hour == 10 && f.minute == 8 && f.second == 36);
  assert(f.weekday == 5 && f.yday == 352 && f.ydays == 365 && f.week == 51 && f.weeks == 53);
  assert(f.quarter == 4 && f.month_days == 31 && !f.leap_year && f.leap_next == 2028);
  assert(std::fabs(f.day_done - 0.4226f) < 0.001f);
  assert(std::fabs(f.week_done - (4 + 0.4226f) / 7) < 0.001f);
  assert(std::fabs(f.year_done - (351 + 0.4226f) / 365) < 0.001f);
  assert(f.day_left_minutes == 831 && f.year_days_left == 13);
  // the moon: two thirds lit and growing, full on the morning of 24 December
  assert(f.waxing && std::fabs(f.moon - 0.66f) < 0.01f);
  const auto full = civil_from_days((f.moon_next + 3600) / 86400);
  assert(full.month == 12 && full.day == 24);

  // The next change of the clock: Sunday 28 March 2027, 01:00 UTC, to UTC+2; a zone without one has none.
  Change c;
  assert(next_change(now, amsterdam, c));
  assert(c.at == last_sunday(2027, 3) && c.offset == 7200);
  assert(!next_change(now, [](int64_t) { return 19800; }, c));
  // and back in October
  assert(next_change(last_sunday(2027, 3) + 10, amsterdam, c) && c.at == last_sunday(2027, 10) && c.offset == 3600);

  char text[16];
  utc_text(3600, text, sizeof text); assert(!strcmp(text, "UTC+1"));
  utc_text(-12600, text, sizeof text); assert(!strcmp(text, "UTC-3:30"));
  utc_text(0, text, sizeof text); assert(!strcmp(text, "UTC"));

  // What each page holds.
  Plan one = plan(true, false, 3, 3);
  assert(one.pages == 1 && holds(one, 0) == Holds::everything);
  Plan square = plan(false, false, 2, 3);  // a 4-inch: the time, the bars, two pages of facts
  assert(square.pages == 4 && holds(square, 0) == Holds::time && holds(square, 1) == Holds::bars && holds(square, 2) == Holds::facts);
  int first, count;
  facts_on(square, 2, first, count); assert(first == 0 && count == 6);
  facts_on(square, 3, first, count); assert(first == 6 && count == 3);
  Plan wide = plan(false, true, 3, 3);  // a 7-inch: the time beside the bars, then the facts
  assert(wide.pages == 2 && holds(wide, 0) == Holds::time_and_bars && holds(wide, 1) == Holds::facts);
  facts_on(wide, 1, first, count); assert(first == 0 && count == 9);
  return 0;
}
