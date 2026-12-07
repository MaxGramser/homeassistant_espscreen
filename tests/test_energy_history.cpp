#include "screen_text_en.h"
// clang++ -std=c++17 -Wall -Wextra -Werror -I. tests/test_energy_history.cpp -o /tmp/test_energy_history && /tmp/test_energy_history
// The energy history's words and arithmetic (components/smart_display/energy_history.h, docs/ENERGY_HISTORY.md).
#include "../components/smart_display/energy_history.h"
#include <cassert>
#include <cstdio>

using namespace energy_history;

// 2026-12-05 00:00 in Amsterdam (UTC+1) is 2026-12-04 23:00 UTC, a Saturday.
constexpr uint32_t SATURDAY = 1796425200;

static Data day(uint16_t back) {
  Data d;
  d.span = DAY; d.back = back; d.t0 = SATURDAY; d.offset = 3600; d.n = 24;
  d.layers = {layer_of("solar"), layer_of("grid")};
  d.series = {std::vector<float>(24, 0.0f), std::vector<float>(24, 0.3f)};
  d.series[0][12] = 1.0f;
  d.series[1][13] = NAN; d.series[0][13] = NAN;
  d.totals = {1.0f, 6.9f};
  d.used = 7.9f;
  return d;
}

int main() {
  // Dates in Home Assistant's zone.
  const Date sat = date_of(SATURDAY, 3600);
  assert(sat.year == 2026 && sat.month == 12 && sat.day == 5 && sat.weekday == 6);
  assert(date_of(0, 0).weekday == 4);
  const Date leap = date_of(1709164800, 0);  // 2024-02-29
  assert(leap.month == 2 && leap.day == 29);

  // Numbers as Home Assistant writes energy.
  assert(kwh(0.68f) == "0.68 kWh");
  assert(kwh(14.66f) == "14.7 kWh");
  assert(kwh(452.0f) == "452 kWh");
  assert(kwh(20.4f, false) == "20.4");
  assert(kwh(NAN) == "--");

  // The period's word.
  assert(period_label(day(0)) == "Today");
  assert(period_label(day(1)) == "Yesterday");
  assert(period_label(day(2)) == "Sat 5 Dec");
  Data week = day(0); week.span = WEEK; week.n = 7; week.t0 = SATURDAY - 5 * 86400;  // Monday 30 Nov
  assert(period_label(week) == "This week");
  week.back = 1; assert(period_label(week) == "Last week");
  week.back = 3; assert(period_label(week) == "30 Nov – 6 Dec");
  Data month = day(1); month.span = MONTH; month.n = 30; month.t0 = 1793487600;  // 2026-11-01 00:00 +01:00
  assert(period_label(month) == "November");
  month.back = 12; month.t0 = 1761951600;  // 2025-11-01
  assert(period_label(month) == "November 2025");
  month.back = 0; assert(period_label(month) == "This month");
  Data year = day(1); year.span = YEAR; year.n = 12; year.t0 = 1735686000;  // 2025-01-01
  assert(period_label(year) == "2025");

  // A finger's bucket.
  assert(bucket_label(day(1), 18, true) == "18:00 – 19:00");
  assert(bucket_label(day(1), 18, false) == "6:00 PM – 7:00 PM");
  Data nov = month; nov.back = 1; nov.t0 = 1793487600;
  assert(bucket_label(nov, 14, true) == "Sun 15 Nov");

  // The words under the bars.
  auto every = [](int) { return true; };
  auto few = [](int n) { return n < 4; };
  auto hours = axis(day(1), true, every);
  assert(hours.size() == 4 && hours[1].first == 6 && hours[1].second == "06:00");
  assert(axis(day(1), true, few).size() == 2);
  auto days = axis(week, true, every);
  assert(days.size() == 7 && days[0].second == "Mon");
  assert(axis(week, true, few)[0].second == "M");
  auto dates = axis(nov, true, every);
  assert(dates.size() == 5 && dates[2].second == "15");

  // The graph's scale and a bar's height.
  const Data d = day(1);
  assert(std::fabs(d.bucket(12) - 1.3f) < 1e-5f);
  assert(std::isnan(d.bucket(13)));
  const Scale s = scale(d);
  assert(s.top > 1.3f && s.top < 1.5f && s.line == 1.0f);

  // The legend and the big number, also under a finger.
  auto legend_of = legend(d, -1, true);
  assert(legend_of.size() == 2 && legend_of[0].name == "Solar" && legend_of[0].value == "1.00 kWh");
  assert(legend(d, 12, true)[1].value == "0.30 kWh");
  Data sun = d; sun.what = SOLAR; sun.layers = {layer_of("solar"), layer_of("return")};
  assert(legend(sun, -1, true)[0].name == "Self-consumed" && legend(sun, -1, true)[1].name == "Exported");
  // A whole-home meter's own layer: Home Assistant's used_home, named as the home.
  Data house = d; house.layers = {layer_of("grid"), layer_of("home")};
  assert(house.layers[1].paint == P_HOME && legend(house, -1, true)[1].name == "Home");
  // Four layers, the most an answer holds (MAX_SERIES): each has its line.
  Data four = d; four.layers = {layer_of("solar"), layer_of("battery"), layer_of("grid"), layer_of("home")};
  four.totals = {1, 1, 1, 1};
  assert(int(four.layers.size()) <= MAX_SERIES && legend(four, -1, true).size() == 4 && legend(four, -1, true)[3].name == "Home");
  assert(std::fabs(headline(d, -1) - 7.9f) < 1e-5f && std::fabs(headline(d, 12) - 1.3f) < 1e-5f);
  Data washer = nov; washer.what = DEVICE; washer.layers = {layer_of("c2")};
  washer.series = {std::vector<float>(30, 0.02f)}; washer.series[0][14] = 2.4f;
  auto washer_legend = legend(washer, -1, true);
  assert(washer_legend[1].value == "2.40 kWh \u00B7 Sun 15");
  assert(layer_of("c2").paint == P_DEVICE && layer_of("c2").device == 2);

  // The arrangement follows the room, never the board.
  assert(arrange(480, 480, 1000) == STACK);
  assert(arrange(480, 320, 1000) == SIDE);
  assert(arrange(800, 480, 1000) == SIDE);
  assert(arrange(320, 480, 1000) == TALL);
  assert(arrange(480, 800, 1000) == TALL);
  assert(arrange(1280, 800, 1000) == PANEL);
  assert(arrange(800, 1280, 1000) == PANEL_TALL);

  // A question and the answer that belongs to it.
  Ask ask; ask.what = DEVICES; ask.span = MONTH; ask.back = 1; ask.page = 1;
  Data answer; answer.what = DEVICES; answer.span = MONTH; answer.back = 1; answer.page = 1;
  assert(ask.answered_by(answer));
  answer.page = 0; assert(!ask.answered_by(answer));

  std::puts("energy history: ok");
  return 0;
}
