// The weather card's full screen on the glass (what a tap on a weather tile opens, weather_card_lvgl.h): the weather
// now, the attributes the entity has, and the forecast's chart of the days or the hours under the Daily | Hourly key.
//
// Compiled on its own, as button_view.cpp and calendar_view.cpp are: every header of this component lands in main.cpp,
// and on Xtensa the literal pool of one object file must stay within reach of all of its code. On 2026-12-11 main.cpp
// left five ESP32-S3 boards (the Waveshare 4-inch B and v4, the SenseCAP Indicator, the reTerminal Sticky and E1001)
// 8.0 KB of the 8 KB floor, its tightest function this card's weather_attributes (docs/RELEASING.md, "The Xtensa
// literal range"). What stays in main.cpp is what the weather tile shares with it: the chart's facts and the colours.
// What proves it: web/wasm/test_weather_detail.mjs, tests/test_weather_week.cpp, the host render's weather round.
#define SD_GLOBALS_ELSEWHERE  // the globals of the headers are main.cpp's (sd_global.h)
#include "runtime_tiles.h"

namespace runtime_tiles {
static lv_obj_t *weather_chart_object(lv_obj_t *parent, int x, int y, int w, int h, weather_chart::Chart &&chart) {
  auto *o = weather_chart::create(parent);
  kit::place(o, {x, y, std::max(1, w), std::max(1, h)});
  weather_chart::set(o, std::move(chart));
  return o;
}

// "SW": the wind's bearing in Home Assistant's sixteen directions.
static std::string wind_direction(float bearing) {
  if (!std::isfinite(bearing)) return "";
  const int k = ((int) std::lround(bearing / 22.5f) % 16 + 16) % 16;
  return tr(txt::ha_wind_direction_n + k);
}

struct WeatherAttribute {
  const char *icon;
  uint16_t caption;
  std::string value;
};

static std::vector<WeatherAttribute> weather_attributes(const Tile &t) {
  const Extra &x = t.extra();
  std::vector<WeatherAttribute> a;
  char b[40];
  auto num = [&](float v) {
    return screen_text::decimal(v, std::fabs(v) < 10 && std::fabs(v - std::round(v)) >= 0.05f ? 1 : 0);
  };
  if (std::isfinite(t.humidity))
    a.push_back(
        {"\U000F058E", txt::ha_weather_attribute_humidity, screen_text::percent((int) std::lround(t.humidity))});
  if (std::isfinite(x.wind)) {
    std::string v = screen_text::with_unit(num(x.wind), x.wind_unit.empty() ? "km/h" : x.wind_unit);
    const std::string dir = wind_direction(x.bearing);
    a.push_back({"\U000F059D", txt::ha_weather_attribute_wind_speed, dir.empty() ? v : v + " " + dir});
  }
  if (std::isfinite(x.pressure)) {
    snprintf(b, sizeof(b), "%.0f", x.pressure);
    a.push_back({"\U000F029A", txt::ha_weather_attribute_air_pressure,
                 screen_text::with_unit(x.pressure < 100 ? num(x.pressure) : std::string(b), x.pressure_unit)});
  }
  if (std::isfinite(x.visibility))
    a.push_back({"\U000F0208", txt::ha_weather_attribute_visibility,
                 screen_text::with_unit(num(x.visibility), x.visibility_unit)});
  return a;
}

// The Daily | Hourly key: two halves of one grey pill, the chosen one white.
static void weather_key_event(lv_event_t *e) {
  const int view = (int) (intptr_t) lv_event_get_user_data(e);
  if (view == weather_view || detail_index >= model.count) return;
  weather_view = view;
  redraw_detail();
}

static int weather_key_w() {
  const lv_font_t *f = label_font ? label_font : detail_font;
  return 2 * (std::max(text_width(tr(txt::ha_weather_view_daily), f), text_width(tr(txt::ha_weather_view_hourly), f)) +
              ui::px(ui::large() ? 28 : 16));
}

static int weather_key_h() {
  const lv_font_t *f = label_font ? label_font : detail_font;
  return std::max(ui::touch_min(), line_of(f) + ui::px(12));
}

static void weather_key(lv_obj_t *parent, int x, int y, bool hours) {
  const lv_font_t *f = label_font ? label_font : detail_font;
  const int w = weather_key_w(), h = weather_key_h(), half = w / 2, in = ui::px(3);
  auto *track = kit::box(parent, {.at = {x, y, w, h}, .radius = kit::ROUND});
  theme::ground(track, theme::TRACK);
  lv_obj_set_style_bg_opa(track, LV_OPA_COVER, 0);
  for (int side = 0; side < 2; ++side) {
    const bool chosen = side == (hours ? 1 : 0);
    const theme::Dress look = theme::half(chosen);
    kit::key(track, {.at = {side ? half : in, in, half - in, h - 2 * in},
                     .words = tr(side ? txt::ha_weather_view_hourly : txt::ha_weather_view_daily),
                     .font = f,
                     .tone = {look.ground, theme::KEY_PRESSED, look.ink, kit::Tone::NEVER},
                     .margin = 0,
                     .on_tap = weather_key_event,
                     .user = (void *) (intptr_t) side,
                     .when = LV_EVENT_CLICKED});
  }
}

// A grey tile of one attribute: its icon and value on a line, Home Assistant's name for it under them.
static int weather_chip_h() {
  const lv_font_t *f = label_font ? label_font : detail_font, *s = small_font ? small_font : detail_font;
  return 2 * ui::px(ui::large() ? 8 : 5) + line_of(f) + line_of(s);
}

static void weather_chip(lv_obj_t *p, int x, int y, int w, const WeatherAttribute &a) {
  const lv_font_t *f = label_font ? label_font : detail_font, *s = small_font ? small_font : detail_font,
                  *ic = watch_icon_font ? watch_icon_font : s;
  const int h = weather_chip_h(), in = ui::px(ui::large() ? 10 : 6), v = ui::px(ui::large() ? 8 : 5), iw = line_of(ic);
  auto *t = kit::box(p, {.at = {x, y, w, h}, .ground = theme::TRACK, .radius = ui::px(ui::large() ? 12 : 8)});
  kit::words(t, a.icon, {.x = in, .y = v + (line_of(f) - iw) / 2, .w = iw + 2, .font = ic, .ink = theme::MUTED});
  kit::words(t, a.value, {.x = in + iw + ui::px(5), .y = v, .w = w - 2 * in - iw - ui::px(5), .font = f});
  kit::words(t, tr(a.caption), {.x = in, .y = v + line_of(f), .w = w - 2 * in, .font = s, .ink = theme::MUTED});
}

// ---- The card: the weather now in one card, the forecast in another under it

struct WeatherFonts {
  const lv_font_t *hero, *icon, *words, *bold, *line, *small, *chip_icon;
};

static WeatherFonts weather_card_fonts(const char *now) {
  const lv_font_t *const value = watch_value_font ? watch_value_font : detail_font;
  WeatherFonts f{setpoint_font ? setpoint_font : value,
                 big_icon_font ? big_icon_font : widgets[0].icon_font,
                 watch_font ? watch_font : detail_font,
                 label_font ? label_font : detail_font,
                 control_font ? control_font : detail_font,
                 small_font ? small_font : detail_font,
                 nullptr};
  f.chip_icon = watch_icon_font ? watch_icon_font : f.small;
  if (!face_covers(f.hero, now)) f.hero = value;
  return f;
}

// What the card says of the weather now, and the room every way of saying it takes.
struct WeatherNow {
  std::string now, condition, high_low, feels;
  std::vector<WeatherAttribute> attributes;
  std::string line;  // the attributes on one muted line, feels like first: the card's top says it only on a third line
  WeatherFonts font;
  int hero;           // the height of the number and its picture
  int hero_w;         // the picture, the number and the words beside it
  int per_row, rows;  // the attributes as tiles under the number
  int beside_w;       // the least width of one attribute beside the number
  int count() const { return (int) attributes.size(); }
};

struct WeatherCard {
  const Tile &t;
  const int pad = overlay_card::pad(), gap = ui::px(ui::large() ? 12 : 6), inset = ui::px(ui::large() ? 16 : 8),
            chip_gap = ui::px(6);
  const int top, width, height;  // the two cards' place under the top bar
  const int inner = width - 2 * inset;

  int across(int n, int each) const { return n * each + std::max(0, n - 1) * chip_gap; }
};

static WeatherNow weather_now(const WeatherCard &k) {
  const Extra &x = k.t.extra();
  WeatherNow w;
  char now[16];
  if (std::isfinite(k.t.current)) snprintf(now, sizeof(now), "%.1f°", k.t.current);
  else snprintf(now, sizeof(now), "--");
  w.now = now;
  w.condition = k.t.available() ? weather_text(k.t.state) : tr(txt::ha_unavailable);
  if (x.forecast.size()) w.high_low = degrees(x.forecast[0].high) + " / " + degrees(x.forecast[0].low);
  if (std::isfinite(x.feels)) w.feels = fill(txt::weather_feels_like, "n", (int) std::lround(x.feels));
  w.attributes = weather_attributes(k.t);
  const WeatherFonts &f = w.font = weather_card_fonts(now);
  w.hero = std::max(line_of(f.hero), line_of(f.icon));
  w.hero_w = line_of(f.icon) + text_width(now, f.hero) + 3 * k.gap +
             std::max({text_width(w.condition, f.words), text_width(w.high_low, f.line), text_width(w.feels, f.line)});

  int widest = 0;
  for (const auto &a : w.attributes) widest = std::max(widest, text_width(a.value, f.bold));
  const int chip = widest + line_of(f.chip_icon) + ui::px(30);
  w.beside_w = std::max(chip, text_width(tr(txt::ha_weather_attribute_air_pressure), f.small) + ui::px(24));
  // Two by two where one row is too narrow.
  const int n = w.count();
  w.per_row = n;
  w.rows = n ? 1 : 0;
  while (w.per_row > 1 && (k.inner - (w.per_row - 1) * k.chip_gap) / w.per_row < chip) {
    w.per_row = (w.per_row + 1) / 2;
    w.rows = (n + w.per_row - 1) / w.per_row;
  }
  w.line = w.feels;
  for (const auto &a : w.attributes) {
    const std::string next = w.line + (w.line.empty() ? "" : " · ") + a.value;
    if (text_width(next, f.small) <= k.inner) w.line = next;
  }
  return w;
}

// Where the attributes stand, from the richest to none at all.
enum class WeatherWords : uint8_t { BESIDE, TILES, LINE, NONE };
struct WeatherPlan {
  WeatherWords words;
  int extra;            // the height the attributes add to the card of the weather now; under zero: not on this card
  bool key_over_chart;  // the Daily | Hourly key over the forecast
  bool key_in_hero;     // or in the card of the weather now, on the smallest glass
};

static int weather_now_height(const WeatherCard &k, const WeatherNow &w, const WeatherPlan &plan) {
  return 2 * k.inset + w.hero + plan.extra;
}

// The richest arrangement whose forecast still reaches the rain row (or the most the forecast can reach at all); where
// none shows anything, the one that leaves the forecast the most room.
static WeatherPlan plan_weather(const WeatherCard &k, const WeatherNow &w, bool key_wanted) {
  const int n = w.count();
  const bool beside = n && k.inner - w.hero_w >= k.across(n, w.beside_w);
  const WeatherPlan plans[] = {
      {WeatherWords::BESIDE, beside ? std::max(0, weather_chip_h() - w.hero) : -1, key_wanted, false},
      {WeatherWords::TILES, n ? k.gap + k.across(w.rows, weather_chip_h()) : -1, key_wanted, false},
      {WeatherWords::LINE, w.line.empty() ? -1 : line_of(w.font.small) + ui::px(4), key_wanted, false},
      {WeatherWords::NONE, 0, key_wanted, false},
      {WeatherWords::NONE, 0, false, key_wanted}};
  constexpr int COUNT = sizeof(plans) / sizeof(plans[0]);
  const auto chart = weather_chart_of(k.t, false);
  int tiers[COUNT], rooms[COUNT], most = -1;
  for (int i = 0; i < COUNT; ++i) {
    tiers[i] = -2;
    rooms[i] = INT_MIN;
    if (plans[i].extra < 0) continue;
    rooms[i] = k.height - weather_now_height(k, w, plans[i]) - k.gap - 2 * k.inset -
               (plans[i].key_over_chart ? weather_key_h() + k.gap : 0);
    tiers[i] = weather_view ? (rooms[i] >= weather_chart::hours_need(chart.fonts) ? 3 : -1)
                            : weather_chart::week_tier(chart, k.inner, rooms[i]);
    most = std::max(most, tiers[i]);
  }
  if (most < 0) return plans[std::max_element(rooms, rooms + COUNT) - rooms];
  for (int i = 0; i < COUNT; ++i)
    if (tiers[i] >= std::min(3, most)) return plans[i];
  return plans[COUNT - 1];
}

// The Daily | Hourly key at the right of the card's top bar where the name centred there leaves it room, as Home
// Assistant's dialog puts its keys in its header. Its right edge is the top bar's (detail_bar): where the outer key at
// the right ends on every page. False where the name stands in its way.
static bool weather_key_in_bar(const WeatherCard &k) {
  const auto edge = detail_bar::right_slot(detail_root);
  const int x = edge.x + edge.w - weather_key_w(),
            middle = detail_bar::glass_left(detail_root) + overlay_card::screen_width() / 2;
  if (middle + text_width(k.t.name, watch_font ? watch_font : detail_font) / 2 + k.gap > x) return false;
  weather_key(detail_root, x, edge.y + (edge.h - weather_key_h()) / 2, weather_view == 1);
  return true;
}

// The condition's two-tone picture, the one the chart draws for a day, in the largest face.
static void weather_picture(lv_obj_t *card, const WeatherCard &k, int x, int y, int size) {
  auto *art = weather_chart::create(card);
  kit::place(art, {x, y, size * 5 / 4, size});
  weather_chart::Chart c;
  c.icon_only = true;
  c.fonts = weather_fonts();
  c.days.push_back({"", k.t.available() ? k.t.state : "exceptional"});
  weather_chart::set(art, std::move(c));
}

// The words at the right of the number: the condition, the high and the low, and what it feels like where the line of
// attributes does not say it already and a third line fits.
static void weather_words(lv_obj_t *card, const WeatherNow &w, const WeatherPlan &plan, int x, int top, int room) {
  const WeatherFonts &f = w.font;
  const lv_font_t *const first = text_width(w.condition, f.words) <= room ? f.words : f.bold;
  const int line_h = line_of(f.line);
  const auto fits = [&](const std::string &words) { return !words.empty() && text_width(words, f.line) <= room; };
  const bool high_low = fits(w.high_low);
  const bool feels = plan.words != WeatherWords::LINE && fits(w.feels) && line_of(first) + 2 * line_h <= w.hero;
  int y = top + (w.hero - line_of(first) - (high_low + feels) * line_h) / 2;
  kit::words(card, w.condition, {.x = x, .y = y, .w = std::max(1, room), .font = first});
  y += line_of(first);
  const auto muted = [&](const std::string &words) {
    kit::words(card, words, {.x = x, .y = y, .w = room, .font = f.line, .ink = theme::MUTED});
    y += line_h;
  };
  if (high_low) muted(w.high_low);
  if (feels) muted(w.feels);
}

static void weather_attributes_in(lv_obj_t *card, const WeatherCard &k, const WeatherNow &w, const WeatherPlan &plan,
                                  int card_h) {
  const int n = w.count(), chip_h = weather_chip_h();
  if (plan.words == WeatherWords::BESIDE) {
    const int each = std::min(ui::px(150), (k.inner - w.hero_w - (n - 1) * k.chip_gap) / n);
    const int x = k.inset + k.inner - k.across(n, each);
    for (int i = 0; i < n; ++i)
      weather_chip(card, x + i * (each + k.chip_gap), (card_h - chip_h) / 2, each, w.attributes[i]);
  } else if (plan.words == WeatherWords::TILES) {
    const int each = (k.inner - (w.per_row - 1) * k.chip_gap) / w.per_row;
    for (int i = 0; i < n; ++i)
      weather_chip(card, k.inset + (i % w.per_row) * (each + k.chip_gap),
                   k.inset + w.hero + k.gap + (i / w.per_row) * (chip_h + k.chip_gap), each, w.attributes[i]);
  } else if (plan.words == WeatherWords::LINE) {
    kit::words(
        card, w.line,
        {.x = k.inset, .y = k.inset + w.hero + ui::px(4), .w = k.inner, .font = w.font.small, .ink = theme::MUTED});
  }
}

static void weather_now_card(const WeatherCard &k, const WeatherNow &w, const WeatherPlan &plan) {
  const WeatherFonts &f = w.font;
  const int card_h = weather_now_height(k, w, plan);
  auto *card = detail_card(k.pad, k.top, k.width, card_h);
  int right = k.width - k.inset;
  if (plan.key_in_hero) {
    right -= weather_key_w();
    weather_key(card, right, k.inset + (w.hero - weather_key_h()) / 2, weather_view == 1);
    right -= k.gap;
  }
  // Where the words need the room the picture goes first, then the number takes a smaller face.
  const int picture = line_of(f.icon),
            least = std::max(text_width(w.condition, f.bold), text_width(w.high_low, f.line));
  const auto leaves = [&](bool with_picture, const lv_font_t *face) {
    return right - k.inset - (with_picture ? picture + k.gap : 0) - text_width(w.now, face) - k.gap >= least;
  };
  const bool with_picture = leaves(true, f.hero);
  const lv_font_t *const face = with_picture || leaves(false, f.hero) || !watch_value_font ? f.hero : watch_value_font;

  const bool beside = plan.words == WeatherWords::BESIDE;
  const int y = beside ? (card_h - w.hero) / 2 : k.inset;
  int x = k.inset;
  if (with_picture) {
    weather_picture(card, k, x, y + (w.hero - picture) / 2, picture);
    x += picture + k.gap;
  }
  const int now_w = text_width(w.now, face);
  kit::words(card, w.now, {.x = x, .y = y + (w.hero - line_of(face)) / 2, .w = now_w + 2, .font = face});
  x += now_w + k.gap;
  weather_words(card, w, plan, x, y, beside ? std::max(0, k.inset + w.hero_w - x) : right - x);
  weather_attributes_in(card, k, w, plan, card_h);
}

static void weather_forecast_card(const WeatherCard &k, const WeatherNow &w, const WeatherPlan &plan) {
  const int above = weather_now_height(k, w, plan) + k.gap, h = k.height - above;
  auto *card = detail_card(k.pad, k.top + above, k.width, h);
  int y = k.inset;
  // The key stands over the middle of the columns it changes.
  if (plan.key_over_chart) {
    weather_key(card, k.inset + std::max(0, (k.inner - weather_key_w()) / 2), y, weather_view == 1);
    y += weather_key_h() + k.gap;
  }
  if (!k.t.extra().forecast.size() && !weather_view)
    kit::words(card, tr(txt::weather_no_forecast),
               {.x = k.inset, .y = y, .w = k.inner, .font = w.font.small, .ink = theme::MUTED});
  else weather_chart_object(card, k.inset, y, k.inner, h - y - k.inset, weather_chart_of(k.t, weather_view == 1));
}

void render_weather_detail(const CardPage &page) {
  // The Daily | Hourly key is there only for a forecast that has hours, as Home Assistant's own card offers a kind of
  // forecast only where the entity has it (a provider with days alone: the key opened an empty chart, 2026-11-17).
  const bool by_hour = !page.t.extra().hours.empty();
  if (!by_hour) weather_view = 0;
  if (opened.status) {
    detail_bar::drop_state(opened.status);
    opened.status = nullptr;
  }
  const int pad = overlay_card::pad(), top = detail_bar::bottom() + ui::px(ui::large() ? 12 : 6);
  const WeatherCard k{.t = page.t, .top = top, .width = page.width - 2 * pad, .height = page.height - top - pad};
  const WeatherNow now = weather_now(k);
  const bool key_wanted = by_hour && !weather_key_in_bar(k);
  const WeatherPlan plan = plan_weather(k, now, key_wanted);
  weather_now_card(k, now, plan);
  weather_forecast_card(k, now, plan);
  card_shaped(page.t, picture_card_shape);
}
}  // namespace runtime_tiles
