// The weather card: now, the next hours and the coming days.
//
// The part of the tile renderer that draws this with LVGL. It belongs to runtime_tiles.h's translation unit: it is
// included there in its place and uses what stands before it there (the model, the widgets, the cards' shared
// helpers). ESPHome also includes every header of a component on its own (esphome.h): there this file is empty,
// which is what RUNTIME_TILES_PARTS is for.
// The full screen a tap opens is drawn in weather_view.cpp, a unit of its own; what stays here the weather tile shares
// with it (the chart's facts, the colours).
// What it knows nothing of: the rules themselves, which are plain C++ without LVGL in weather_chart.h, weather_week.h.
// What proves it: web/wasm/test_weather_detail.mjs, tests/test_weather_week.cpp.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
// ---- Weather card: now, the next hours and the coming days, with rain ----
// The colour of a condition's icon on a card: the sky of the one weather table (tile_controls::weather_sky), the same
// the chart beside it draws its marks in.
inline uint32_t weather_color_raw(const std::string &c) { return tile_controls::weather_sky(c); }
inline uint32_t weather_accent(const std::string &c) { return theme::foreground(weather_color_raw(c)); }
inline std::string degrees(float value) {
  if (!std::isfinite(value)) return "--";
  char b[16];
  snprintf(b, sizeof(b), "%.0f°", value);
  return b;
}

// ---- The weather card (design study 10-09, weather_chart.h): what a tap on a weather tile opens ----
// Home Assistant's more-info dialog in its order: the weather now (its icon, the temperature, the condition, today's
// high and low, feels like), the attributes the entity has (humidity, wind with its direction, air pressure,
// visibility), and the forecast under a Daily | Hourly key, the days as columns in a light grid over one chart. The
// arrangement follows the forecast: the richest one that leaves the chart its highest tier (weather_week.h) wins, so a
// small glass drops the attributes to one line, then that line, then moves the key into the top card.
inline int weather_view = 0;  // 0 daily, 1 hourly
inline uint32_t weather_page_shown() { return (uint32_t) weather_view; }
// The chart's faces, from the smallest step up: the look's fonts, never a size of the chart's own.
inline weather_chart::Fonts weather_fonts() {
  const lv_font_t *icon = widgets[0].icon_font ? widgets[0].icon_font : mini_icon_font;
  const lv_font_t *small = small_font ? small_font : detail_font, *mini = mini_icon_font ? mini_icon_font : icon,
                  *tiny = watch_icon_font ? watch_icon_font : mini;
  const lv_font_t *bold = label_font ? label_font : detail_font, *big_text = control_font ? control_font : small;
  const lv_font_t *head = watch_font ? watch_font : bold, *value = watch_value_font ? watch_value_font : head;
  weather_chart::Fonts f;
  f.levels[0] = {small, tiny, tiny, bold, small, small};
  f.levels[1] = {small, mini, tiny, bold, small, small};
  f.levels[2] = {big_text, icon, mini, head, big_text, small};
  f.levels[3] = {head, big_icon_font ? big_icon_font : icon, icon, value, head, big_text};
  f.marks = {tiny, mini, icon};
  f.axis = small;
  return f;
}

// Today's weekday, Sunday 0, from the screen's clock; -1 while it is not set.
inline int weather_today() {
  const auto now = now_time ? now_time() : esphome::ESPTime{};
  return now.is_valid() && now.day_of_week >= 1 && now.day_of_week <= 7 ? now.day_of_week - 1 : -1;
}

inline weather_chart::Chart weather_chart_of(const Tile &t, bool hourly) {
  namespace ww = weather_week;
  const Extra &x = t.extra();
  weather_chart::Chart c;
  c.hourly = hourly;
  c.large = ui::large();
  c.fonts = weather_fonts();
  c.unit = x.rain_unit.empty() ? "mm" : x.rain_unit;
  c.fahrenheit = t.unit.find('F') != std::string::npos;
  const int today = weather_today();
  c.today = today >= 0 ? today : (x.forecast.size() && x.forecast[0].weekday >= 0 ? x.forecast[0].weekday : 0);
  for (int k = 0; k < 7; ++k) c.weekdays.push_back(tr(txt::date_weekdays_short + k));
  c.days.reserve(std::min(x.forecast.size(), (size_t) ww::DAYS));
  c.hours.reserve(std::min(x.hours.size(), (size_t) ww::HOURS));
  for (size_t k = 0; k < x.forecast.size() && k < (size_t) ww::DAYS; ++k) {
    const auto &f = x.forecast[k];
    ww::Day d;
    // The first day says Today when it is today (Home Assistant's word); the others their short name in the screen's
    // language; an older app sent only the two letters of the tile.
    if (f.weekday >= 0)
      d.name = k == 0 && f.weekday == c.today ? tr(txt::ha_today) : tr(txt::date_weekdays_short + f.weekday);
    else d.name = f.day;
    d.condition = f.condition;
    d.high = f.high;
    d.low = f.low;
    d.mm = f.mm;
    d.chance = f.rain;
    c.days.push_back(d);
  }
  // The hours count from today's midnight; an older app sends only their times, which run on past midnight.
  int day = 0, last = -1;
  for (size_t i = 0; i < x.hours.size() && i < (size_t) ww::HOURS; ++i) {
    const auto &h = x.hours[i];
    ww::Hour o;
    if (h.at >= 0) o.at = h.at;
    else {
      const int hour = atoi(h.time.c_str());
      if (last >= 0 && hour < last) ++day;
      last = hour;
      o.at = 24 * day + hour;
    }
    o.condition = h.condition;
    o.temp = h.temp;
    o.mm = h.mm;
    c.hours.push_back(o);
  }
  const auto now = now_time ? now_time() : esphome::ESPTime{};
  c.now = now.is_valid() ? now.hour : (c.hours.empty() ? 0 : c.hours.front().at);
  // The week's columns are the forecast's days: a list that starts tomorrow (or still yesterday) moves the hours and
  // now to its first day's midnight, so today's line is not drawn under tomorrow (GitHub #280). The hourly strip keeps
  // today.
  const int shift = hourly ? 0 : ww::first_day_from_today(x.forecast.empty() ? -1 : x.forecast[0].weekday, today);
  if (shift) {
    for (auto &h : c.hours) h.at -= 24 * shift;
    c.now = std::max(0, c.now - 24 * shift);
    c.today = ((c.today + shift) % 7 + 7) % 7;
  }
  return c;
}

// The weather card's full screen (weather_view.cpp, a unit of its own for the Xtensa literal range): its now, its
// attributes and the chart of the days or the hours under the Daily | Hourly key, `width` x `height` of the card layer.
void render_weather_detail(const CardPage &page);
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
