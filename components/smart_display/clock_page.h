#pragma once
// The clock tile's own page (module clock_page, docs/CLOCK_FACES.md "The clock's page"): what it says about the moment,
// worked out from the time alone. Free of LVGL and of ESPHome, so tests/test_clock_page.cpp holds every figure.
//
// What it knows: the calendar (the ISO week and how many weeks a year has, the day of the year, leap years, quarters),
// how far the day, the week, the month and the year have come, the moon's phase from its mean cycle (good to a few
// hours, as a calendar's moon is), and the next change of the clock in the zone, found by asking `offset_at` for the
// zone's offset from UTC at any moment (the screen's own time zone, which Home Assistant gives it).
// What it does not know: how it is drawn (module_clock_page.cpp) or where the time comes from.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>

namespace clock_page {

// A day as days since 1970-01-01 and back (Howard Hinnant's civil calendar, proleptic Gregorian).
inline int64_t days_from_civil(int y, int m, int d) {
  y -= m <= 2;
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + static_cast<int64_t>(doe) - 719468;
}

struct Civil {
  int year, month, day;
};

inline Civil civil_from_days(int64_t z) {
  z += 719468;
  const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
  const unsigned doe = static_cast<unsigned>(z - era * 146097);
  const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const unsigned mp = (5 * doy + 2) / 153;
  const int d = static_cast<int>(doy - (153 * mp + 2) / 5 + 1), m = static_cast<int>(mp < 10 ? mp + 3 : mp - 9);
  return {static_cast<int>(yoe + era * 400) + (m <= 2), m, d};
}

inline bool leap(int y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }
inline int days_in_year(int y) { return leap(y) ? 366 : 365; }
inline int days_in_month(int y, int m) {
  static const int DAYS[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  return m == 2 && leap(y) ? 29 : DAYS[(m - 1) % 12];
}

inline int next_leap(int y) {
  do ++y;
  while (!leap(y));
  return y;
}

// 1 Monday .. 7 Sunday
inline int iso_weekday(int64_t days) {
  return static_cast<int>(((days % 7) + 7 + 3) % 7) + 1;
}  // 1970-01-01 was a Thursday
// An ISO year has 53 weeks when it starts on a Thursday, or on a Wednesday in a leap year.
inline int iso_weeks(int y) {
  const int first = iso_weekday(days_from_civil(y, 1, 1));
  return first == 4 || (first == 3 && leap(y)) ? 53 : 52;
}

// The ISO week of a day and the ISO year it belongs to.
inline void iso_week(int y, int m, int d, int &week, int &year) {
  const int64_t days = days_from_civil(y, m, d);
  const int yday = static_cast<int>(days - days_from_civil(y, 1, 1)) + 1;
  week = (yday - iso_weekday(days) + 10) / 7;
  year = y;
  if (week < 1) {
    year = y - 1;
    week = iso_weeks(year);
  } else if (week > iso_weeks(y)) {
    year = y + 1;
    week = 1;
  }
}

// The local moment the page shows: the wall clock of the zone and its offset from UTC.
struct Moment {
  int64_t epoch = 0;   // seconds since 1970, UTC
  int32_t offset = 0;  // the zone's offset from UTC now, in seconds
};

inline Moment moment(int64_t epoch, int32_t offset) { return {epoch, offset}; }

// The moon: its age in days into the mean synodic month, from a new moon of 6 January 2000, 18:14 UTC.
constexpr double SYNODIC = 29.530588853;
constexpr int64_t NEW_MOON = 947182440;
inline double moon_age(int64_t epoch) {
  const double age = std::fmod((epoch - NEW_MOON) / 86400.0, SYNODIC);
  return age < 0 ? age + SYNODIC : age;
}

// The part of the disc that is lit, 0 (new) .. 1 (full).
inline float moon_lit(int64_t epoch) {
  return static_cast<float>((1 - std::cos(2 * 3.14159265358979 * moon_age(epoch) / SYNODIC)) / 2);
}

// Everything the page says, at one moment.
struct Facts {
  int year = 1970, month = 1, day = 1, hour = 0, minute = 0, second = 0;
  int weekday = 1;            // 1 Monday .. 7 Sunday
  int yday = 1, ydays = 365;  // the day of the year and how many the year has
  int week = 1, weeks = 52;   // the ISO week and how many weeks its ISO year has
  int month_days = 31, quarter = 1;
  bool leap_year = false;
  int leap_next = 1972;                                              // the next leap year after this one
  float day_done = 0, week_done = 0, month_done = 0, year_done = 0;  // 0..1
  int day_left_minutes = 0;                                          // minutes left in the day
  int year_days_left = 0;                                            // whole days left in the year after today
  float moon = 0;                                                    // the part of the disc that is lit
  bool waxing = true;
  int64_t moon_next = 0;  // the next full moon while it waxes, the next new moon while it wanes
};

inline Facts facts(const Moment &m) {
  Facts f;
  const int64_t local = m.epoch + m.offset;
  int64_t days = local >= 0 ? local / 86400 : (local - 86399) / 86400;
  const int secs = static_cast<int>(local - days * 86400);
  const Civil c = civil_from_days(days);
  f.year = c.year;
  f.month = c.month;
  f.day = c.day;
  f.hour = secs / 3600;
  f.minute = secs / 60 % 60;
  f.second = secs % 60;
  f.weekday = iso_weekday(days);
  f.yday = static_cast<int>(days - days_from_civil(c.year, 1, 1)) + 1;
  f.ydays = days_in_year(c.year);
  int wy = c.year;
  iso_week(c.year, c.month, c.day, f.week, wy);
  f.weeks = iso_weeks(wy);
  f.month_days = days_in_month(c.year, c.month);
  f.quarter = (c.month - 1) / 3 + 1;
  f.leap_year = leap(c.year);
  f.leap_next = next_leap(c.year);
  const float day = secs / 86400.f;
  f.day_done = day;
  f.week_done = (f.weekday - 1 + day) / 7.f;
  f.month_done = (c.day - 1 + day) / f.month_days;
  f.year_done = (f.yday - 1 + day) / f.ydays;
  f.day_left_minutes = (86400 - secs) / 60;
  f.year_days_left = f.ydays - f.yday;
  f.moon = moon_lit(m.epoch);
  const double age = moon_age(m.epoch);
  f.waxing = age < SYNODIC / 2;
  f.moon_next = m.epoch + static_cast<int64_t>(((f.waxing ? SYNODIC / 2 : SYNODIC) - age) * 86400);
  return f;
}

// The next change of the zone's offset after `from`, within `days` days: when it happens and the offset after it.
// false when the zone keeps one offset all that time. `offset_at` gives the zone's offset from UTC at a moment.
struct Change {
  int64_t at = 0;
  int32_t offset = 0;
};

inline bool next_change(int64_t from, const std::function<int32_t(int64_t)> &offset_at, Change &out, int days = 400) {
  const int32_t now = offset_at(from);
  int64_t lo = from, hi = 0;
  bool found = false;
  // a day at a time, then halving to the minute: the clocks change on a whole minute (most on a whole hour)
  for (int d = 1; d <= days; ++d) {
    const int64_t t = from + static_cast<int64_t>(d) * 86400;
    if (offset_at(t) != now) {
      hi = t;
      found = true;
      break;
    }
    lo = t;
  }
  if (!found) return false;
  while (hi - lo > 60) {
    const int64_t mid = lo + (hi - lo) / 2;
    (offset_at(mid) != now ? hi : lo) = mid;
  }
  out.at = hi - hi % 60;
  if (offset_at(out.at) == now) out.at += 60;
  out.offset = offset_at(out.at);
  return true;
}

// "UTC+1", "UTC-3:30", "UTC" for an offset in seconds.
inline void utc_text(int32_t offset, char *out, int size) {
  const int a = offset < 0 ? -offset : offset, h = a / 3600, mm = a / 60 % 60;
  if (!offset) {
    snprintf(out, size, "UTC");
    return;
  }
  if (mm) snprintf(out, size, "UTC%c%d:%02d", offset < 0 ? '-' : '+', h, mm);
  else snprintf(out, size, "UTC%c%d", offset < 0 ? '-' : '+', h);
}

// ---- Where things stand on the glass (free of LVGL, sizes from the caller's ui scale) ----
// Wide glass with room for everything holds one page: the time and the bars at the left, the facts at the right.
// Elsewhere the page is paged, as every page that holds more than fits (page_bar.h): the time (with the bars where they
// fit), the bars, and the facts, as many rows as a page holds.
constexpr int FACTS = 9;
struct Plan {
  bool one = false;         // everything on one page
  bool bars_first = false;  // the bars share the first page with the time
  int cols = 2, rows = 1;   // the facts' grid on a page of facts
  int pages = 1;
  int fact_pages() const {
    const int per = cols * rows;
    return (FACTS + per - 1) / per;
  }
};

// `fits_one`: the caller measured that the one-page layout fits. `hero_bars`: the time and the bars fit one page.
// `cols`: the facts' columns that fit, `rows`: the rows a page of facts holds.
inline Plan plan(bool fits_one, bool hero_bars, int cols, int rows) {
  Plan p;
  p.cols = cols < 1 ? 1 : cols;
  p.rows = rows < 1 ? 1 : rows;
  if (fits_one) {
    p.one = true;
    p.pages = 1;
    return p;
  }
  p.bars_first = hero_bars;
  p.pages = (hero_bars ? 1 : 2) + p.fact_pages();
  return p;
}

// What page `n` of a paged plan holds.
enum class Holds { everything, time_and_bars, time, bars, facts };
inline Holds holds(const Plan &p, int n) {
  if (p.one) return Holds::everything;
  if (n == 0) return p.bars_first ? Holds::time_and_bars : Holds::time;
  if (n == 1 && !p.bars_first) return Holds::bars;
  return Holds::facts;
}

// The first fact and how many stand on page `n` (a page of facts).
inline void facts_on(const Plan &p, int n, int &first, int &count) {
  const int index = n - (p.bars_first ? 1 : 2), per = p.cols * p.rows;
  first = index * per;
  count = first >= FACTS ? 0 : (FACTS - first < per ? FACTS - first : per);
}

}  // namespace clock_page
