// The weather tile: its forecast and its week.
//
// The part of the tile renderer that draws this with LVGL. It belongs to runtime_tiles.h's translation unit: it is
// included there in its place and uses what stands before it there (the model, the widgets, the cards' shared
// helpers). ESPHome also includes every header of a component on its own (esphome.h): there this file is empty,
// which is what RUNTIME_TILES_PARTS is for.
// What it knows nothing of: the rules themselves, which are plain C++ without LVGL in forecast_tile.h, weather_week.h.
// What proves it: tests/test_forecast_tile.cpp, tests/test_weather_week.cpp.
#ifdef RUNTIME_TILES_PARTS
namespace runtime_tiles {
// ---- The weather tile's forecast (firmware 0.3.3): forecast_tile.h decides where, this draws ----
// Today among the forecast's days: the day's short name as the manager wrote it (screen.date.weekdays_min) against
// the screen's own clock in the same words. -1 while the clock is not set, or when the two speak another language.
inline int forecast_today(const Tile &t) {
  const auto now = now_time ? now_time() : esphome::ESPTime{};
  if (!now.is_valid() || now.day_of_week < 1 || now.day_of_week > 7) return -1;
  const std::string name = tr(txt::date_weekdays_min + now.day_of_week - 1);
  const auto &days = t.extra().forecast;
  for (size_t k = 0; k < days.size() && k < (size_t) forecast_tile::DAYS; ++k)
    if (days[k].day == name) return (int) k;
  return -1;
}

// A rounded bar with a second one inside it: the week's range as the track, one day's range as the fill.
inline lv_obj_t *part_bar(Widgets &w, unsigned i, int x, int y, int width, int height) {
  auto *&p = w.parts[i];
  if (!p) {
    p = lv_obj_create(w.extra);
    for (auto *o : {p, lv_obj_create(p)}) {
      lv_obj_remove_style_all(o);
      lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
      lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
      lv_obj_set_clickable(o, false);
      lv_obj_set_scrollable(o, false);
    }
    lv_obj_set_style_bg_grad_dir(lv_obj_get_child(p, 0), LV_GRAD_DIR_HOR, 0);
  }
  kit::place(p, {x, y, std::max(1, width), std::max(1, height)});
  return p;
}

// ---- What the week and the forecast share: the weather now, and the parts they show anew on every render

// The weather now as a tile says it, in the tile's faces.
struct TileWeather {
  std::string now, condition, feels;
  const lv_font_t *bold, *text;
  uint32_t sky;  // the condition's colour
  int circle;    // the look's circle
};

inline TileWeather tile_weather(const Widgets &w, const Tile &t) {
  char now[16];
  if (std::isfinite(t.current)) snprintf(now, sizeof(now), "%.0f°", t.current);
  else snprintf(now, sizeof(now), "--");
  const float feels = t.extra().feels;
  return {now,
          t.available() ? weather_text(t.state) : tr(txt::ha_unavailable),
          std::isfinite(feels) ? fill(txt::weather_feels_like, "n", (int) std::lround(feels)) : "",
          w.title_font ? w.title_font : lv_obj_get_style_text_font(w.title, LV_PART_MAIN),
          w.value_font,
          t.available() ? weather_color_raw(t.state) : theme::STATE_OFF,
          w.base_circle > 0 ? w.base_circle : ui::px(ui::large() ? 54 : 36)};
}

// The parts of a weather tile. Each day has its own colours, so every one is set on every render: the palette pass that
// colours the other custom cards leaves these parts alone. What is not asked for stays hidden.
struct WeatherParts {
  Widgets &w;

  void begin(Drawn drawn, int width, int height) {
    begin_extra(w, drawn, width, height);
    for (auto *p : w.parts)
      if (p) lv_obj_set_hidden(p, true);
  }
  static lv_obj_t *show(lv_obj_t *p) {
    lv_obj_set_hidden(p, false);
    return p;
  }
  lv_obj_t *words(unsigned i, const lv_font_t *font, int x, int y, int width, lv_text_align_t align,
                  const std::string &s, uint32_t color) {
    auto *p = show(part_label(w, i, font, x, y, width, align, s));
    if (lv_label_get_long_mode(p) != LV_LABEL_LONG_DOT) lv_label_set_long_mode(p, LV_LABEL_LONG_DOT);
    set_color(p, LV_STYLE_TEXT_COLOR, lv_color_hex(color));
    return p;
  }
  lv_obj_t *dot(unsigned i, int x, int y, int size) { return show(part_dot(w, i, x, y, size)); }
  // The circle in the condition's colour with its icon, as on every other card (parts 0 and 1).
  void sky(const Tile &t, const TileWeather &now, int x, int y, int size, const lv_font_t *glyph) {
    auto *disc = dot(0, x, y, size);
    set_color(disc, LV_STYLE_BG_COLOR,
              lv_color_hex(t.available() ? theme::field(now.sky, 38) : theme::hex(theme::TRACK)));
    theme::rim(disc, true);
    words(1, glyph, x, y + (size - line_of(glyph)) / 2, size, LV_TEXT_ALIGN_CENTER,
          t.available() ? weather_icon(t.state) : "\U000F0595",
          t.available() ? theme::icon(now.sky) : theme::hex(theme::OFF));
  }
};

// ---- The weather tile's week (design study 10-09): a card of two rows or more, or a whole page ----
// The card's head row as every card has it (its circle and icon, its name, the condition, the temperature large at the
// end), the week under it in the same light grid as the card a tap opens. A wide, low card (a 4x2) puts the weather
// now in a column at the left, a light line, and the week over the full height at the right, where it reaches a higher
// tier. A card of one row has the same column with the temperature beside its circle, as the forecast always had it.
// A tile set to the next hours (display hourly) has the same head, and under it or beside it the hours' curve with its
// time axis (the card's Hourly view) where the room holds it, else a column per hour in the form of one line.
struct WeekPlan {
  enum class Head : uint8_t { ROW, COLUMN, LOW } head;
  const lv_font_t *temperature, *line;
  int column;       // the width of the weather now at the left, none for a head row
  kit::Rect chart;  // where the week goes
};

// The largest of the temperature's faces that leaves `under` below it.
inline const lv_font_t *temperature_face(const std::string &now, const lv_font_t *value, int room, int under) {
  for (const lv_font_t *f : {setpoint_font ? setpoint_font : value, value, watch_font})
    if (f && face_covers(f, now) && line_of(f) + under <= room) return f;
  return nullptr;
}

inline std::string high_low(const Tile &t) {
  const auto &days = t.extra().forecast;
  return days.size() ? degrees(days[0].high) + " / " + degrees(days[0].low) : "";
}

inline WeekPlan plan_week(const Tile &t, const TileWeather &now, int width, int height) {
  const int circle = now.circle, gap = ui::px(ui::large() ? 10 : 6);
  const lv_font_t *const value = watch_value_font ? watch_value_font : now.bold, *const line = control_font
                                                                                                   ? control_font
                                                                                                   : now.text;
  const auto column = [&](WeekPlan::Head head, const lv_font_t *face, int w) {
    const int x = w + gap + 1 + gap;
    return WeekPlan{head, face, line, w, {x, 0, width - x, height}};
  };
  if (width < height * 12 / 5)
    return {WeekPlan::Head::ROW, value, line, 0, {0, circle + gap, width, height - circle - gap}};
  if (height < circle + gap + line_of(value) + line_of(line)) {
    // The largest face that leaves the condition its line under it; else the largest that fits alone.
    const lv_font_t *face = temperature_face(now.now, value, height, line_of(now.text));
    if (!face) face = temperature_face(now.now, value, height, 0);
    if (!face) face = now.bold;
    const int words = line_of(face) + line_of(now.text) <= height ? text_width(now.condition, now.text) : 0;
    return column(WeekPlan::Head::LOW, face,
                  std::min(circle, height) + gap + std::max(text_width(now.now, face), words) + gap);
  }
  const lv_font_t *face = setpoint_font ? setpoint_font : value;
  if (!face_covers(face, now.now) || circle + gap + line_of(face) + line_of(line) > height) face = value;
  const int words = std::max(text_width(t.name, now.bold), text_width(now.condition, now.text));
  return column(WeekPlan::Head::COLUMN, face,
                std::max({circle + gap + words, text_width(now.now, face), text_width(high_low(t), line)}) + gap);
}

// The light line between the weather now and the week beside it (part 6).
inline void week_rule(WeatherParts &parts, int x, int height) {
  auto *rule = parts.dot(6, x, ui::px(4), 1);
  lv_obj_set_size(rule, 1, height - ui::px(8));
  lv_obj_set_style_radius(rule, 0, 0);
  set_color(rule, LV_STYLE_BG_COLOR, theme::color(theme::dark ? theme::RAISED_LINE : theme::LINE));
}

#ifdef ESP_PLATFORM
void week_head(WeatherParts &parts, const Tile &t, const TileWeather &now, const WeekPlan &plan, int width,
                      int height);
#else
inline void week_head(WeatherParts &parts, const Tile &t, const TileWeather &now, const WeekPlan &plan, int width,
                      int height) {
  const bool large = ui::large(), low = plan.head == WeekPlan::Head::LOW;
  const uint32_t ink = theme::hex(theme::INK), muted = theme::hex(theme::MUTED);
  const int gap = ui::px(large ? 10 : 6), circle = low ? std::min(now.circle, height) : now.circle, x = circle + gap;
  const int bold_h = line_of(now.bold), text_h = line_of(now.text), y = (circle - bold_h - text_h) / 2;
  const auto left = [&](unsigned i, const lv_font_t *font, int at_x, int at_y, int w, const std::string &s,
                        uint32_t color) { parts.words(i, font, at_x, at_y, w, LV_TEXT_ALIGN_LEFT, s, color); };
  parts.sky(t, now, 0, low ? (height - circle) / 2 : 0, circle, parts.w.icon_font);
  if (low) {
    const int face_h = line_of(plan.temperature), under = face_h + text_h <= height ? text_h : 0;
    const int top = (height - face_h - under) / 2;
    left(4, plan.temperature, x, top, plan.column - x, now.now, ink);
    if (under) left(3, now.text, x, top + face_h, plan.column - x, now.condition, muted);
    week_rule(parts, plan.column + gap, height);
    return;
  }
  if (plan.head == WeekPlan::Head::COLUMN) {
    const std::string range = high_low(t);
    const int face_h = line_of(plan.temperature),
              top = now.circle + (height - circle - face_h - line_of(plan.line)) / 2;
    left(2, now.bold, x, y, plan.column - x, t.name, ink);
    left(3, now.text, x, y + bold_h, plan.column - x, now.condition, muted);
    left(4, plan.temperature, 0, top, plan.column, now.now, ink);
    if (!range.empty()) left(7, plan.line, 0, top + face_h, plan.column, range, muted);
    week_rule(parts, plan.column + gap, height);
    return;
  }
  // The temperature large at the end of the row where it fits beside the name; the line under the name says the
  // condition, and feels like where there is room for it.
  int right = width;
  const int now_w = text_width(now.now, plan.temperature), face_h = line_of(plan.temperature);
  if (face_h <= circle + ui::px(6) && width - now_w - x >= ui::px(large ? 110 : 70)) {
    parts.words(4, plan.temperature, width - now_w - 2, (circle - face_h) / 2, now_w + 2, LV_TEXT_ALIGN_RIGHT, now.now,
                ink);
    right = width - now_w - gap;
  }
  const std::string both = now.condition + " · " + now.feels;
  const bool feels = !now.feels.empty() && text_width(both, now.text) <= right - x;
  left(2, now.bold, x, y, right - x, t.name, ink);
  left(3, now.text, x, y + bold_h, right - x, feels ? both : now.condition, muted);
}
#endif

// False when the week fits in no tier here: the card then keeps the forecast's own forms.
inline bool render_week(Widgets &w, const Tile &t, const TileWeather &now, int width, int height) {
  const bool by_hour = t.display == "hourly" && t.extra().hours.size() >= 2;
  const WeekPlan plan = plan_week(t, now, width, height);
  const bool low = plan.head == WeekPlan::Head::LOW;
  auto chart = weather_chart_of(t, by_hour);
  if (!by_hour || low || !weather_chart::hours_fit(chart, plan.chart.w, plan.chart.h)) {
    if (by_hour) {
      // Too low for the curve: the hours as columns from the running one.
      chart.hourly = false;
      chart.strip = true;
      chart.days = weather_week::hour_columns(chart.hours, chart.now);
    }
    // A card of two rows or more shows the line at least; one of a single row the days. The hours' columns go anywhere.
    const int tier = weather_chart::week_tier(chart, plan.chart.w, plan.chart.h);
    if (tier < 0 || (!low && tier < 1 && !chart.strip)) return false;
  }
  WeatherParts parts{w};
  parts.begin(Drawn::WEEK, width, height);
  week_head(parts, t, now, plan, width, height);
  // The week or the hours: one object that owns what it draws (weather_chart.h).
  auto *&p = w.parts[5];
  if (!p) p = weather_chart::create(w.extra);
  kit::place(WeatherParts::show(p), plan.chart);
  weather_chart::set(p, std::move(chart));
  return true;
}

// ---- The forecast in the forms of forecast_tile.h, where the week fits nowhere
// The weather now (the condition in its circle, the temperature, the word) and the coming days, in the form the card's
// cell holds: days as columns beside it on a card of one row, as rows under it with the week's range as bars on a
// taller one.

// The columns' days: the coming ones, or for a tile set to the next hours a column per hour from the running one (its
// time, its condition, its temperature, no low and no pill): the CYD's double card is too low for the week's one line.
inline roomy::List<Forecast> forecast_hours(const Tile &t) {
  roomy::List<Forecast> hours;
  const auto chart = weather_chart_of(t, true);
  for (const auto &column : weather_week::hour_columns(chart.hours, chart.now, forecast_tile::DAYS)) {
    Forecast f;
    f.day = column.name;
    f.condition = column.condition;
    f.high = column.high;
    f.mm = column.mm;
    hours.push_back(f);
  }
  return hours;
}

struct ForecastFonts {
  const lv_font_t *bold, *text, *icon;
  const lv_font_t *faces[forecast_tile::FACES];  // the temperature's, from the largest
};

inline bool rains(const Forecast &f) { return std::isfinite(f.rain) && f.rain >= 30; }
inline std::string rain_words(const Forecast &f) { return screen_text::percent((int) std::lround(f.rain)); }

// What the plan asks of the words and the faces (forecast_tile::layout).
inline forecast_tile::Metrics forecast_metrics(const TileWeather &now, const ForecastFonts &font,
                                               const roomy::List<Forecast> &days, int count,
                                               const std::string &long_line) {
  namespace ft = forecast_tile;
  ft::Metrics m;
  m.large = ui::large();
  for (int f = 0; f < ft::FACES; ++f) {
    const bool usable = font.faces[f] && face_covers(font.faces[f], now.now);
    m.face_h[f] = usable ? line_of(font.faces[f]) : 0;
    m.face_w[f] = usable ? text_width(now.now, font.faces[f]) + 2 : 0;
  }
  m.text_h = line_of(font.text);
  m.bold_h = line_of(font.bold);
  m.icon_h = line_of(font.icon);
  m.circle = now.circle;
  m.cond_w = text_width(now.condition, font.text) + 2;
  m.line_w = text_width(long_line, font.text) + 2;
  for (int k = 0; k < count; ++k) {
    const auto &f = days[k];
    const int high = text_width(degrees(f.high), font.bold),
              low = std::isfinite(f.low) ? text_width(degrees(f.low), font.text) : 0;
    m.temps_w = std::max(m.temps_w, low ? high + ui::px(m.large ? 4 : 2) + low : high);
    m.high_w = std::max(m.high_w, high + 2);
    m.low_w = std::max(m.low_w, low + 2);
    m.name_w = std::max(m.name_w, text_width(f.day, font.text) + 2);
    m.row_name_w = std::max(m.row_name_w, text_width(f.day, font.bold) + 2);
    if (!rains(f)) continue;
    m.rain = true;
    m.rain_w = std::max(m.rain_w, text_width(rain_words(f), font.text) + 2);
  }
  return m;
}

// The forecast on its tile: what every row and column of it is drawn with.
struct ForecastTile {
  WeatherParts parts;
  const Tile &t;
  const roomy::List<Forecast> &days;
  const forecast_tile::Layout &plan;
  const ForecastFonts &font;
  const bool by_hour;
  const uint32_t ink = theme::hex(theme::INK), muted = theme::hex(theme::MUTED),
                 rain = theme::foreground(theme::ha::RAIN);

  void words(unsigned i, const lv_font_t *face, const forecast_tile::Rect &r, lv_text_align_t align,
             const std::string &s, uint32_t color) {
    parts.words(i, face, r.x, r.y, r.w, align, s, color);
  }
};

// A day's range on the week's: a bar from its low to its high, in the colours of the two temperatures.
inline void forecast_bar(ForecastTile &c, unsigned part, const forecast_tile::Rect &r, const Forecast &f, float lowest,
                         float highest) {
  auto *track = WeatherParts::show(part_bar(c.parts.w, part, r.x, r.y, r.w, r.h));
  set_color(track, LV_STYLE_BG_COLOR, theme::color(theme::TRACK));
  auto *bar = lv_obj_get_child(track, 0);
  const bool known = std::isfinite(f.low) && std::isfinite(f.high) && std::isfinite(lowest);
  lv_obj_set_hidden(bar, !known);
  if (!known) return;
  const float span = highest > lowest ? highest - lowest : 1.0f;
  const auto at = [&](float v) { return (int) std::lround((v - lowest) / span * r.w); };
  const auto color = [&](float v) {
    const bool fahrenheit = c.t.unit.find('F') != std::string::npos;
    return lv_color_hex(theme::temperature(fahrenheit ? (v - 32) * 5 / 9 : v));
  };
  const int from = at(f.low), to = at(f.high);
  kit::place(bar, {std::min(from, r.w - r.h), 0, std::max(r.h, to - from), r.h});
  set_color(bar, LV_STYLE_BG_COLOR, color(f.low));
  set_color(bar, LV_STYLE_BG_GRAD_COLOR, color(f.high));
}

inline void forecast_rows(ForecastTile &c, int count) {
  float lowest = INFINITY, highest = -INFINITY;
  for (int k = 0; k < count; ++k) {
    if (std::isfinite(c.days[k].low)) lowest = std::min(lowest, c.days[k].low);
    if (std::isfinite(c.days[k].high)) highest = std::max(highest, c.days[k].high);
  }
  for (int k = 0; k < c.plan.days; ++k) {
    const auto &f = c.days[k];
    const auto &r = c.plan.rows[k];
    const unsigned part = 4 + k * 6;
    c.words(part, c.font.bold, r.name, LV_TEXT_ALIGN_LEFT, f.day, c.ink);
    c.words(part + 1, c.font.icon, r.icon, LV_TEXT_ALIGN_CENTER, weather_icon(f.condition),
            weather_accent(f.condition));
    if (!r.rain.empty() && rains(f)) c.words(part + 2, c.font.text, r.rain, LV_TEXT_ALIGN_LEFT, rain_words(f), c.rain);
    if (std::isfinite(f.low)) c.words(part + 3, c.font.text, r.low, LV_TEXT_ALIGN_RIGHT, degrees(f.low), c.muted);
    if (!c.by_hour) forecast_bar(c, part + 4, r.bar, f, lowest, highest);  // an hour has no range
    c.words(part + 5, c.font.bold, r.high, LV_TEXT_ALIGN_RIGHT, degrees(f.high), c.ink);
  }
}

// Today's pill, below everything else it stands behind (part 4).
inline void forecast_pill(ForecastTile &c) {
  const auto &r = c.plan.pill;
  if (r.empty()) return;
  auto *pill = c.parts.dot(4, r.x, r.y, 0);
  lv_obj_set_size(pill, r.w, r.h);
  lv_obj_set_style_radius(pill, std::min(ui::px(ui::large() ? 14 : 9), r.h / 2), 0);
  set_color(pill, LV_STYLE_BG_COLOR, theme::color(theme::TRACK));
  if (lv_obj_get_index(pill) != 0) lv_obj_move_to_index(pill, 0);
}

inline void forecast_columns(ForecastTile &c) {
  const lv_font_t *const bold = c.font.bold, *const text = c.font.text;
  // The high in the title font and the low beside it in the value font, on one baseline.
  const int low_drop = (bold->line_height - bold->base_line) - (text->line_height - text->base_line);
  const int space = ui::px(ui::large() ? 4 : 2);
  forecast_pill(c);
  for (int k = 0; k < c.plan.days; ++k) {
    const auto &f = c.days[k];
    const auto &r = c.plan.columns[k];
    const unsigned part = 5 + k * 5;
    const bool beside = r.name.y > r.icon.y;
    if (!r.name.empty())
      c.words(part, text, r.name, beside ? LV_TEXT_ALIGN_LEFT : LV_TEXT_ALIGN_CENTER, f.day, c.muted);
    c.words(part + 1, c.font.icon, r.icon, LV_TEXT_ALIGN_CENTER, weather_icon(f.condition),
            weather_accent(f.condition));
    const std::string high = degrees(f.high), low = std::isfinite(f.low) ? degrees(f.low) : "";
    const int high_w = text_width(high, bold), low_w = low.empty() ? 0 : text_width(low, text);
    const int x = r.temps.x + (r.temps.w - (low.empty() ? high_w : high_w + space + low_w)) / 2;
    c.words(part + 2, bold, {x, r.temps.y, high_w + 2, r.temps.h}, LV_TEXT_ALIGN_LEFT, high, c.ink);
    if (!low.empty())
      c.words(part + 3, text, {x + high_w + space, r.temps.y + low_drop, low_w + 2, line_of(text)}, LV_TEXT_ALIGN_LEFT,
              low, c.muted);
    if (!r.rain.empty() && rains(f)) c.words(part + 4, text, r.rain, LV_TEXT_ALIGN_CENTER, rain_words(f), c.rain);
  }
}

inline void render_forecast(Widgets &w, const Tile &t, int width, int height) {
  namespace ft = forecast_tile;
  const TileWeather now = tile_weather(w, t);
  if (render_week(w, t, now, width, height)) return;
  const bool by_hour = t.display == "hourly" && t.extra().hours.size() >= 2;
  const roomy::List<Forecast> hours = by_hour ? forecast_hours(t) : roomy::List<Forecast>{};
  const auto &days = by_hour ? hours : t.extra().forecast;
  const int count = (int) std::min<size_t>(days.size(), ft::DAYS);
  const ForecastFonts font{
      now.bold, now.text, mini_icon_font ? mini_icon_font : w.icon_font, {setpoint_font, watch_value_font, watch_font}};
  const std::string long_line = now.feels.empty() ? now.condition : now.condition + " · " + now.feels;
  const ft::Metrics m = forecast_metrics(now, font, days, count, long_line);
  const auto plan = ft::layout(m, width, height, count, by_hour ? -1 : forecast_today(t), t.row_span() > 1 || w.full);
  const bool rows = plan.form == ft::Form::rows;

  ForecastTile c{.parts = {w}, .t = t, .days = days, .plan = plan, .font = font, .by_hour = by_hour};
  c.parts.begin(rows ? Drawn::FORECAST_ROWS : Drawn::FORECAST, width, height);
  if (!plan.circle.empty())
    c.parts.sky(t, now, plan.circle.x, plan.circle.y, plan.circle.w,
                plan.circle.w >= m.circle || !mini_icon_font ? w.icon_font : mini_icon_font);
  if (plan.face >= 0) {
    c.words(2, font.faces[plan.face], plan.temp, LV_TEXT_ALIGN_LEFT, now.now, c.ink);
    if (!plan.line.empty())
      c.words(3, font.text, plan.line, LV_TEXT_ALIGN_LEFT, plan.long_line ? long_line : now.condition, c.muted);
  }
  if (rows) forecast_rows(c, count);
  else forecast_columns(c);
}

// The trend of the manager's 24 history samples, an illustration (12-09): the averages gentled and placed
// (graph_picture::place), a monotone curve through them, one even, light tone beneath and soft sides (extra_edges). A
// board with PSRAM draws it as a picture of its own, one smooth line computed between pixels (graph_picture.h); a board
// without draws the same curve with LVGL's line through rounded points a few pixels apart (curve_steps). The open card
// shows the values themselves (history_card_lvgl.h); this one only their shape.
inline void render_graph(Widgets &w, const Tile &t, int x, int y, int width, int height) {
  const bool large = ui::large();
  begin_extra(w, Drawn::GRAPH, x + width, y + height);
  const int stroke = ui::px(large ? 3 : 2);
  float xs[graph_picture::MOST], ys[graph_picture::MOST];
  const unsigned n = graph_picture::place(t.history.data(), t.history.size(), width, height, stroke, xs, ys);
  w.fill_x = x;
  w.fill_y = y;
  w.fill_base = height;
  w.fill_opa = theme::area(0).opa;
  w.fill_w = width;
  if (graph_as_picture()) {
    if (w.parts[0]) lv_obj_set_hidden(w.parts[0], true);
    auto &g = state_on<GraphPicture>(w);
    const bool same = g.n == n && g.x == x && g.y == y && g.w == width && g.h == height && g.stroke == stroke &&
                      std::equal(xs, xs + n, g.xs) && std::equal(ys, ys + n, g.ys);
    std::copy(xs, xs + n, g.xs);
    std::copy(ys, ys + n, g.ys);
    g.n = n;
    g.x = x;
    g.y = y;
    g.w = width;
    g.h = height;
    g.stroke = stroke;
    if (!same) lv_obj_invalidate(w.extra);
    return;
  }
  w.face_state.reset();
  unsigned count =
      n >= 2 ? history_view::monotone(xs, ys, n, history_view::curve_steps(xs[1] - xs[0], ui::px(large ? 7 : 5)),
                                      w.points, POINT_BUFFER)
             : 0;
  for (unsigned i = 0; i < count; ++i) {
    w.points[i].x = std::clamp<lv_value_precise_t>(w.points[i].x, 0, width - 1);
    w.points[i].y = std::clamp<lv_value_precise_t>(w.points[i].y, 0, height - 1);
  }
  auto *line = part_line(w, 0, w.points, count, stroke, x, y);
  lv_obj_set_hidden(line, false);
  w.fill_points = w.points;
  w.fill_count = count;
}

// Sun path: horizon, an arc from sunrise to sunset and the sun at the current
// position (or below the horizon at night). Wide cards only.
inline void render_sunpath(Widgets &w, const Tile &t, int width, int height) {
  const bool large = ui::large();
  begin_extra(w, Drawn::SUNPATH, width, height);
  const lv_font_t *title_font = w.title_font;  // the card's own, as in render_clock
  int title_h = lv_font_get_line_height(title_font), text_h = lv_font_get_line_height(w.value_font);
  // The sun's glow is the widest thing on the path: the path keeps half of it from either side of the card, so the sun
  // at rise or set (and clamped there at night) stays inside it (firmware 0.2.104; the standard look's glow is 30 px
  // against a 14 px margin, and stuck out a pixel).
  const int size = ui::px(large ? 18 : 10), glow = size + (ui::px(large ? 12 : 6));
  int horizon = height - text_h - (ui::px(large ? 4 : 2)), top = title_h + (ui::px(large ? 4 : 2)),
      x0 = std::max(ui::px(large ? 14 : 8), (glow + 1) / 2), x1 = width - x0;
  part_label(w, 0, title_font, 0, 0, width, LV_TEXT_ALIGN_LEFT,
             t.name.empty() ? std::string(tr(txt::sun_name)) : t.name);
  part_label(w, 1, w.value_font, 0, horizon + (ui::px(large ? 3 : 1)), width / 2, LV_TEXT_ALIGN_LEFT,
             fill(txt::sun_rise, "time",
                  screen_text::clock_text(t.extra().sunrise, screen_settings::current.clock_24h != 0, true)));
  part_label(w, 2, w.value_font, width / 2, horizon + (ui::px(large ? 3 : 1)), width / 2, LV_TEXT_ALIGN_RIGHT,
             fill(txt::sun_set, "time",
                  screen_text::clock_text(t.extra().sunset, screen_settings::current.clock_24h != 0, true)));
  auto now = now_time ? now_time() : esphome::ESPTime{};
  int rise = minutes_of(t.extra().sunrise), set = minutes_of(t.extra().sunset),
      minute = now.is_valid() ? now.hour * 60 + now.minute : -1;
  bool day = t.state == "above_horizon";
  float fraction = 0.5f;
  if (rise >= 0 && set >= 0 && minute >= 0) {
    if (day) {
      int span = (set - rise + 1440) % 1440;
      if (!span) span = 1;
      fraction = std::clamp(float((minute - rise + 1440) % 1440) / span, 0.0f, 1.0f);
    } else {
      int span = (rise - set + 1440) % 1440;
      if (!span) span = 1;
      fraction = std::clamp(float((minute - set + 1440) % 1440) / span, 0.0f, 1.0f);
    }
  }
  const unsigned segments = 40;
  float amplitude = day ? float(horizon - top) : float(height - text_h - horizon - (ui::px(large ? 2 : 1)));
  auto *arc = w.points, *travelled = w.points + segments + 1, *line = w.points + 2 * segments + 3;
  for (unsigned i = 0; i <= segments; ++i) {
    float a = 3.14159265f * i / segments;
    arc[i] = {(lv_value_precise_t) (x0 + (x1 - x0) * float(i) / segments),
              (lv_value_precise_t) (day ? horizon - sinf(a) * amplitude : horizon + sinf(a) * amplitude)};
  }
  unsigned filled = std::min(segments, unsigned(fraction * segments));
  for (unsigned i = 0; i <= filled; ++i) travelled[i] = arc[i];
  float sa = 3.14159265f * fraction;
  lv_point_precise_t sun = {
      (lv_value_precise_t) (x0 + (x1 - x0) * fraction),
      (lv_value_precise_t) (day ? horizon - sinf(sa) * amplitude : horizon + sinf(sa) * amplitude)};
  travelled[filled + 1] = sun;
  line[0] = {(lv_value_precise_t) 0, (lv_value_precise_t) horizon};
  line[1] = {(lv_value_precise_t) (width - 1), (lv_value_precise_t) horizon};
  const uint32_t path = theme::hex(theme::SUN_PATH),
                 accent = theme::mark(day ? theme::ha::ORANGE : theme::foreground(theme::ha::NIGHT_SKY)),
                 disc = day ? theme::ha::SUNNY : theme::hex(theme::MOON);
  lv_obj_set_style_line_color(part_line(w, 3, line, 2, 2), lv_color_hex(path), 0);
  lv_obj_set_style_line_color(part_line(w, 4, arc, segments + 1, ui::px(large ? 2 : 1)), lv_color_hex(path), 0);
  lv_obj_set_style_line_color(part_line(w, 5, travelled, filled + 2, ui::px(large ? 4 : 3)), lv_color_hex(accent), 0);
  // The sun and the moon as an orb with a glow (theme::orb, theme::gone): full by day, its outline by night.
  auto *halo = part_dot(w, 6, int(sun.x) - glow / 2, int(sun.y) - glow / 2, glow);
  lv_obj_set_style_bg_color(halo, lv_color_hex(disc), 0);
  lv_obj_set_style_bg_opa(halo, theme::gone(LV_OPA_30), 0);
  auto *body = part_dot(w, 7, int(sun.x) - size / 2, int(sun.y) - size / 2, size);
  const theme::Dress orb = theme::orb(disc, day);
  lv_obj_set_style_bg_color(body, lv_color_hex(orb.ground), 0);
  theme::rim(body, orb.rim > 0);
  if (day) {
    w.fill_points = travelled;
    w.fill_count = filled + 2;
    w.fill_x = 0;
    w.fill_y = 0;
    w.fill_base = horizon;
    const theme::Dress under = theme::area(theme::ha::SUNNY);
    w.fill_color = lv_color_hex(under.ground);
    w.fill_opa = under.opa;
  }
}

// Its words in the card's ink, the times muted. The path, the area under it and the sun set their own colours on every
// render: from the card's palette the area was orange after a change of it and yellow again a minute later.
inline void paint_sunpath(Widgets &w, lv_color_t ink, lv_color_t muted) {
  for (unsigned i = 0; i < 3; ++i)
    if (w.parts[i]) set_color(w.parts[i], LV_STYLE_TEXT_COLOR, i ? muted : ink);
}
}  // namespace runtime_tiles
#endif  // RUNTIME_TILES_PARTS
