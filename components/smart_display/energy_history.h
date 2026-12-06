#pragma once
// The energy history (module energy_history, tier full; docs/ENERGY_HISTORY.md): what the house used, what the sun
// made and what each device took, a day, a week, a month or a year at a time, as Home Assistant's Energy dashboard
// works it out. The app does the sums (screen_manager/app/energy_history.py) and sends one view of one period.
//
// What it knows: that answer (Data), the question the card stands on (Ask), and how a period, a bar and a number read
// in the screen's language. It picks the card's arrangement from the room the glass gives it, never from a board.
// What it does not know: LVGL, the app, Home Assistant. module_energy_history.cpp paints it and hears the finger.
//
// Pure: tests/test_energy_history.cpp checks it on a PC; tests/test_energy_history.py checks the app's numbers it draws.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "history_view.h"
#include "screen_text.h"

namespace energy_history {

enum What : uint8_t { USAGE, SOLAR, DEVICES, DEVICE };
enum Span : uint8_t { DAY, WEEK, MONTH, YEAR };
constexpr const char *WHAT_WORDS[] = {"usage", "solar", "devices", "device"};
constexpr const char *SPAN_WORDS[] = {"day", "week", "month", "year"};
inline bool what_of(const std::string &word, What &out) {
  for (uint8_t i = 0; i < 4; ++i) if (word == WHAT_WORDS[i]) { out = What(i); return true; }
  return false;
}
inline bool span_of(const std::string &word, Span &out) {
  for (uint8_t i = 0; i < 4; ++i) if (word == SPAN_WORDS[i]) { out = Span(i); return true; }
  return false;
}

// What an answer may hold: a month's days at most, four layers of a bar (the sun, the battery, the grid and what a
// whole-home meter counts beyond them), a page of twelve devices.
constexpr int MAX_BUCKETS = 31, MAX_SERIES = 4, MAX_ROWS = 12;
constexpr size_t NAME_BYTES = 48;

// The colour of a layer, by the app's key: Home Assistant's energy colours, and a device's from its chart palette by
// its place in the Energy settings (c0 ... c8). "home" is what a whole-home meter counts that no source explains, the
// usage graph's used_home, in Home Assistant's primary colour.
enum Paint : uint8_t { P_SOLAR, P_BATTERY, P_GRID, P_RETURN, P_DEVICE, P_HOME };
struct Layer { Paint paint = P_GRID; uint8_t device = 0; };
inline Layer layer_of(const std::string &key) {
  if (key == "solar") return {P_SOLAR, 0};
  if (key == "battery") return {P_BATTERY, 0};
  if (key == "return") return {P_RETURN, 0};
  if (key == "home") return {P_HOME, 0};
  if (key.size() == 2 && key[0] == 'c' && key[1] >= '0' && key[1] <= '8') return {P_DEVICE, uint8_t(key[1] - '0')};
  return {P_GRID, 0};
}
// A device's colour is theme::CHART_1 + its `device`: Home Assistant's chart palette (theme.h).

struct Row {
  std::string entity, name;
  float value = 0;
  uint8_t color = 0;       // its place in the palette; 255 for Untracked
  uint16_t inside = 0;     // the devices inside it: a tap opens them
  uint32_t icon = 0;       // a glyph of the icon font, 0 for none
};

struct Data {
  What what = USAGE;
  Span span = DAY;
  uint16_t back = 0;
  uint32_t t0 = 0;         // the first bucket's start, unix time
  int32_t offset = 0;      // Home Assistant's zone east of UTC at the start, seconds
  uint8_t n = 0;           // buckets
  int8_t now = -1;         // the bucket that holds now, -1 for a period in the past
  std::vector<Layer> layers;
  std::vector<std::vector<float>> series;  // per layer, per bucket; NAN where the recorder has nothing
  std::vector<float> totals;               // per layer, the period's
  std::vector<float> forecast;             // empty, or a bucket's solar forecast from now on
  float used = 0;                          // the house's use (usage, devices), what the sun made (solar), the device's (device)
  std::string id, name;                    // the device or the group the answer is of
  // The devices: the page of rows, what they measure together and what none of them does.
  std::vector<Row> rows;
  float tracked = 0, untracked = 0, biggest = 0;
  uint8_t page = 0, pages = 1;
  bool error = false;
  // A bucket's whole bar, the layers summed; NAN where none has a value.
  float bucket(int i) const {
    float sum = 0; bool any = false;
    for (const auto &s : series) if (i < int(s.size()) && std::isfinite(s[i])) { sum += s[i]; any = true; }
    return any ? sum : NAN;
  }
};

// The question the card stands on. A tab, a period key, a page or a group asks again.
struct Ask {
  What what = USAGE;
  Span span = DAY;
  uint16_t back = 0;
  std::string id;          // the device (DEVICE), or the group whose devices the list shows (DEVICES)
  uint8_t page = 0, per = 4;
  bool answered_by(const Data &d) const {
    return d.what == what && d.span == span && d.back == back && (what == USAGE || what == SOLAR || d.id == id) &&
           (what != DEVICES || d.page == page);
  }
};

// ---- Numbers, as Home Assistant writes energy: two decimals below 10, one below 100, none above
// (formatEnergy in data/energy.ts), in the screen's number style.
inline int decimals(float v) { v = std::fabs(v); return v >= 100 ? 0 : v >= 10 ? 1 : 2; }
inline std::string kwh(float v, bool unit = true) {
  if (!std::isfinite(v)) return "--";
  return history_view::number(v, decimals(v), unit ? "kWh" : "");
}

// ---- Dates, in Home Assistant's zone
struct Date { int year = 1970, month = 1, day = 1, weekday = 4; };  // weekday counts from Sunday
inline Date date_of(int64_t epoch, int32_t offset) {
  int64_t local = epoch + offset;
  int64_t days = local >= 0 ? local / 86400 : (local - 86399) / 86400;
  Date d;
  d.weekday = int((((days + 4) % 7) + 7) % 7);
  // Howard Hinnant's civil_from_days.
  int64_t z = days + 719468, era = (z >= 0 ? z : z - 146096) / 146097;
  unsigned doe = unsigned(z - era * 146097), yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
  d.day = int(doy - (153 * mp + 2) / 5 + 1);
  d.month = int(mp < 10 ? mp + 3 : mp - 9);
  d.year = int(yoe + era * 400 + (d.month <= 2));
  return d;
}
// The start of bucket `i`: an hour for a day, a day for a week or a month, a month for a year (calendar months).
inline int64_t bucket_start(const Data &d, int i) {
  if (d.span == DAY) return int64_t(d.t0) + int64_t(i) * 3600;
  if (d.span != YEAR) return int64_t(d.t0) + int64_t(i) * 86400;  // a day with a clock change moves its label an hour
  return int64_t(d.t0) + int64_t(i) * 2629746;                     // within the month it names
}

inline std::string weekday_short(int weekday) { return screen_text::tr(screen_text::txt::date_weekdays_short + weekday); }
inline std::string month_name(int month) { return screen_text::tr(screen_text::txt::date_months + (month - 1)); }
inline std::string month_short(int month) { return screen_text::tr(screen_text::txt::date_months_short + (month - 1)); }
inline std::string day_month(const Date &d) {
  using namespace screen_text;
  return fill(fill(txt::date_day_month, "day", d.day), "month", month_short(d.month));
}

// The period's word above its number: Today, Yesterday, This week, a day, a week, a month or a year further back.
inline std::string period_label(const Data &d) {
  using namespace screen_text;
  const Date first = date_of(d.t0, d.offset);
  switch (d.span) {
    case DAY:
      if (d.back == 0) return tr(txt::energy_history_today);
      if (d.back == 1) return tr(txt::energy_history_yesterday);
      return fill(fill(fill(txt::date_full, "weekday", weekday_short(first.weekday)), "day", std::to_string(first.day)), "month",
                  month_short(first.month));
    case WEEK: {
      if (d.back == 0) return tr(txt::energy_history_this_week);
      if (d.back == 1) return tr(txt::energy_history_last_week);
      const Date last = date_of(int64_t(d.t0) + 6 * 86400, d.offset);
      return day_month(first) + " – " + day_month(last);
    }
    case MONTH:
      if (d.back == 0) return tr(txt::energy_history_this_month);
    {
      // A month of another year than this one says its year.
      const int now_year = (first.year * 12 + (first.month - 1) + d.back) / 12;
      return month_name(first.month) + (now_year != first.year ? " " + std::to_string(first.year) : "");
    }
    case YEAR:
      if (d.back == 0) return tr(txt::energy_history_this_year);
      return std::to_string(first.year);
  }
  return "";
}

// What a finger on bucket `i` says in the period's place: an hour, a day, a month.
inline std::string bucket_label(const Data &d, int i, bool h24) {
  const int64_t at = bucket_start(d, i);
  const Date day = date_of(at, d.offset);
  switch (d.span) {
    case DAY: return history_view::clock(at, d.offset, h24, false) + " – " + history_view::clock(at + 3600, d.offset, h24, false);
    case WEEK:
    case MONTH: return weekday_short(day.weekday) + " " + day_month(day);
    case YEAR: return month_name(day.month) + " " + std::to_string(day.year);
  }
  return "";
}

// A bucket in a word or two, for the legend's highest: an hour, a weekday and a day, a month.
inline std::string bucket_short(const Data &d, int i, bool h24) {
  const int64_t at = bucket_start(d, i);
  const Date day = date_of(at, d.offset);
  switch (d.span) {
    case DAY: return history_view::clock(at, d.offset, h24, false);
    case WEEK:
    case MONTH: return weekday_short(day.weekday) + " " + std::to_string(day.day);
    case YEAR: return month_short(day.month);
  }
  return "";
}

// The words under the bars, at the buckets they stand under: the hours a quarter of a day apart (half a day where those
// do not fit), every weekday, every week's first day of a month, every month's first letter of a year.
// `fits(n)` says whether `n` labels of the widest of these fit side by side.
template <typename Fits>
std::vector<std::pair<int, std::string>> axis(const Data &d, bool h24, Fits fits) {
  std::vector<std::pair<int, std::string>> out;
  switch (d.span) {
    case DAY: {
      const int step = fits(4) ? 6 : 12;
      for (int h = 0; h < d.n; h += step) out.push_back({h, history_view::axis_clock(bucket_start(d, h), d.offset, h24)});
      break;
    }
    case WEEK:
      for (int i = 0; i < d.n; ++i) {
        std::string w = weekday_short(date_of(bucket_start(d, i), d.offset).weekday);
        out.push_back({i, fits(7) ? w : w.substr(0, 1)});
      }
      break;
    case MONTH:
      for (int i = 0; i < d.n; i += 7) out.push_back({i, std::to_string(i + 1)});
      break;
    case YEAR:
      for (int i = 0; i < d.n; ++i) {
        std::string m = month_short(i + 1);
        if (!fits(12)) { if (i % 3) continue; }
        out.push_back({i, m});
      }
      break;
  }
  return out;
}

// The graph's height: the tallest bar (or forecast) and a tenth over it, and one line across at a round value.
struct Scale { float top = 1, line = 0.5f; };
inline Scale scale(const Data &d) {
  float most = 0;
  for (int i = 0; i < d.n; ++i) {
    const float b = d.bucket(i);
    if (std::isfinite(b)) most = std::max(most, b);
    if (i < int(d.forecast.size()) && std::isfinite(d.forecast[i])) most = std::max(most, d.forecast[i]);
  }
  Scale s;
  s.top = std::max(most, 0.01f) * 1.1f;
  static const float steps[] = {0.05f, 0.1f, 0.2f, 0.25f, 0.5f, 1, 2, 2.5f, 5, 10, 20, 25, 50, 100, 200, 250, 500, 1000, 2000, 5000};
  s.line = steps[0];
  for (float step : steps) if (step <= s.top * 0.8f) s.line = step;
  return s;
}

// ---- The arrangement, from the room the card has (docs/ENERGY_HISTORY.md, "On every glass"): a big glass lying down
// puts a panel of the sources and the devices beside the graph and standing up under it; a wide, low glass puts the
// number beside the graph, a narrow, tall one above it with its legend under it; a glass that is neither puts the number
// above the graph with its legend at its right.
enum Arrangement : uint8_t { STACK, SIDE, TALL, PANEL, PANEL_TALL };
inline Arrangement arrange(int width, int height, int panel_min_px) {
  if (width >= panel_min_px && width > height) return PANEL;
  if (height >= panel_min_px && height > width) return PANEL_TALL;
  if (width * 10 >= height * 14) return SIDE;
  if (height * 10 >= width * 14) return TALL;
  return STACK;
}

// The legend under or beside the number: a layer's total, or for a device its average and its highest bucket.
struct Legend { std::string name, value; int layer = -1; };
inline std::vector<Legend> legend(const Data &d, int finger, bool h24) {
  using namespace screen_text;
  std::vector<Legend> out;
  if (d.what == DEVICES) {
    out.push_back({tr(txt::energy_history_devices), kwh(d.tracked), -2});
    out.push_back({tr(txt::energy_untracked), kwh(d.untracked), -3});
    return out;
  }
  if (d.what == DEVICE) {
    if (d.series.empty()) return out;
    const auto &s = d.series[0];
    float sum = 0, high = -1; int count = 0, at = -1;
    for (int i = 0; i < int(s.size()); ++i) {
      if (!std::isfinite(s[i])) continue;
      sum += s[i]; ++count;
      if (s[i] > high) { high = s[i]; at = i; }
    }
    if (count) out.push_back({tr(txt::energy_history_average), kwh(sum / count), -1});
    if (at >= 0) out.push_back({tr(txt::energy_history_highest), kwh(high) + " · " + bucket_short(d, at, h24), -1});
    return out;
  }
  for (size_t l = 0; l < d.layers.size(); ++l) {
    std::string name;
    switch (d.layers[l].paint) {
      case P_SOLAR: name = tr(d.what == SOLAR ? txt::energy_history_self_consumed : txt::energy_solar); break;
      case P_BATTERY: name = tr(txt::energy_battery); break;
      case P_RETURN: name = tr(txt::energy_history_exported); break;
      case P_HOME: name = tr(txt::energy_home); break;
      default: name = tr(txt::energy_grid); break;
    }
    float v = l < d.totals.size() ? d.totals[l] : 0;
    if (finger >= 0 && l < d.series.size() && finger < int(d.series[l].size())) v = d.series[l][finger];
    out.push_back({name, kwh(std::isfinite(v) ? v : 0), int(l)});
  }
  return out;
}

// The big number: the period's (or under a finger the bucket's) use, what the sun made, the device's.
inline float headline(const Data &d, int finger) {
  if (finger >= 0 && finger < d.n) return d.bucket(finger);
  return d.used;
}

// A step back or forward stays within what the app answers: two years of days, two years of weeks and months, ten years.
inline uint16_t max_back(Span s) { return s == DAY ? 730 : s == WEEK ? 104 : s == MONTH ? 24 : 10; }

}  // namespace energy_history
