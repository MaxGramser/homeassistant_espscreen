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

void render_weather_detail(const CardPage &page) {
  auto &t = page.t;
  const bool large = ui::large();
  const int width = page.width, height = page.height;
  const Extra &x = t.extra();
  // The Daily | Hourly key is there only for a forecast that has hours, as Home Assistant's own card offers a kind of
  // forecast only where the entity has it (a provider with days alone: the key opened an empty chart, 2026-11-17).
  const bool by_hour = !x.hours.empty();
  if (!by_hour) weather_view = 0;
  if (opened.status) {
    detail_bar::drop_state(opened.status);
    opened.status = nullptr;
  }
  const int pad = overlay_card::pad(), gap = ui::px(large ? 12 : 6), gi = ui::px(large ? 12 : 6),
            card_pad = ui::px(large ? 16 : 8);
  const int top = detail_bar::bottom() + gap;
  const int area_w = width - 2 * pad, area_h = height - top - pad, inner = area_w - 2 * card_pad;
  const lv_font_t *hero_font = setpoint_font ? setpoint_font : (watch_value_font ? watch_value_font : detail_font);
  const lv_font_t *big_icon = big_icon_font ? big_icon_font : widgets[0].icon_font;
  const lv_font_t *words_font = watch_font ? watch_font : detail_font, *bold = label_font ? label_font : detail_font;
  const lv_font_t *line_font = control_font ? control_font : detail_font,
                  *small = small_font ? small_font : detail_font;
  const auto attrs = weather_attributes(t);
  const int n = attrs.size();
  char now[16];
  if (std::isfinite(t.current)) snprintf(now, sizeof(now), "%.1f°", t.current);
  else snprintf(now, sizeof(now), "--");
  if (!face_covers(hero_font, now)) hero_font = watch_value_font ? watch_value_font : detail_font;
  const std::string cond = t.available() ? weather_text(t.state) : tr(txt::ha_unavailable);
  std::string hl;
  if (x.forecast.size()) hl = degrees(x.forecast[0].high) + " / " + degrees(x.forecast[0].low);
  const std::string feels =
      std::isfinite(x.feels) ? fill(txt::weather_feels_like, "n", (int) std::lround(x.feels)) : "";
  const int hero = std::max(line_of(hero_font), line_of(big_icon));
  int widest = 0;
  for (auto &a : attrs) widest = std::max(widest, text_width(a.value, bold));
  // The attributes: a row of tiles (two by two where one row is too narrow), one muted line, or none.
  int per_row = n, rows = n ? 1 : 0;
  while (per_row > 1 && (inner - (per_row - 1) * ui::px(6)) / per_row <
                            widest + line_of(watch_icon_font ? watch_icon_font : small) + ui::px(30)) {
    per_row = (per_row + 1) / 2;
    rows = (n + per_row - 1) / per_row;
  }
  const int tiles_h = rows * weather_chip_h() + std::max(0, rows - 1) * ui::px(6);
  // The line of attributes starts with feels like, which the card's top says only where it has a third line.
  std::string line = std::isfinite(x.feels) ? fill(txt::weather_feels_like, "n", (int) std::lround(x.feels)) : "";
  for (auto &a : attrs) {
    std::string next = line + (line.empty() ? "" : " · ") + a.value;
    if (text_width(next, small) <= inner) line = next;
  }
  const int hero_w = line_of(big_icon) + gi + text_width(now, hero_font) + gi +
                     std::max({text_width(cond, words_font), text_width(hl, line_font), text_width(feels, line_font)}) +
                     gi;
  const int beside_w = std::max(widest + line_of(watch_icon_font ? watch_icon_font : small) + ui::px(30),
                                text_width(tr(txt::ha_weather_attribute_air_pressure), small) + ui::px(24));
  const bool beside = n && inner - hero_w >= n * beside_w + (n - 1) * ui::px(6);
  struct Option {
    int extra;
    bool title, key_in_hero, beside;
  };
  // The key stands at the right of the card's top bar where the name centred there leaves it room, as Home
  // Assistant's dialog puts its keys in its header; else over the forecast, or in the top card on the smallest glass.
  // Its right edge is the top bar's (detail_bar): where the outer key at the right ends on every page.
  const auto edge = detail_bar::right_slot(detail_root);
  const int key_x = edge.x + edge.w - weather_key_w(),
            middle = detail_bar::glass_left(detail_root) + overlay_card::screen_width() / 2;
  const lv_font_t *heading = watch_font ? watch_font : detail_font;
  const bool key_top = by_hour && middle + text_width(t.name, heading) / 2 + gap <= key_x;
  if (key_top) weather_key(detail_root, key_x, edge.y + (edge.h - weather_key_h()) / 2, weather_view == 1);
  const bool title = by_hour && !key_top;
  const Option options[] = {{beside ? std::max(0, weather_chip_h() - hero) : -1, title, false, true},
                            {n ? gi + tiles_h : -1, title, false, false},
                            {line.empty() ? -1 : line_of(small) + ui::px(4), title, false, false},
                            {0, title, false, false},
                            {0, false, by_hour && !key_top, false}};
  const auto chart_proto = weather_chart_of(t, false);
  // The richest arrangement whose forecast still reaches the rain row (or the most the forecast can reach at all);
  // where none shows anything, the one that leaves the forecast the most room.
  int tiers[5], rooms[5], most = -1;
  for (int i = 0; i < 5; ++i) {
    const auto &o = options[i];
    tiers[i] = -2;
    rooms[i] = -1;
    if (o.extra < 0) continue;
    const int now_h = 2 * card_pad + hero + o.extra;
    rooms[i] = area_h - now_h - gap - 2 * card_pad - (o.title ? weather_key_h() + gi : 0);
    tiers[i] = weather_view ? (rooms[i] >= weather_chart::hours_need(chart_proto.fonts) ? 3 : -1)
                            : weather_chart::week_tier(chart_proto, inner, rooms[i]);
    most = std::max(most, tiers[i]);
  }
  Option best = options[4];
  if (most < 0) {
    int room = -1;
    for (int i = 0; i < 5; ++i)
      if (rooms[i] > room) {
        room = rooms[i];
        best = options[i];
      }
  } else
    for (int i = 0; i < 5; ++i)
      if (tiers[i] >= std::min(3, most)) {
        best = options[i];
        break;
      }
  // The weather now.
  const int now_h = 2 * card_pad + hero + best.extra;
  auto *card = detail_card(pad, top, area_w, now_h);
  int right = area_w - card_pad;
  if (best.key_in_hero) {
    right -= weather_key_w();
    weather_key(card, right, card_pad + (hero - weather_key_h()) / 2, weather_view == 1);
    right -= gi;
  }
  const int words_min = std::max(text_width(cond, bold), text_width(hl, line_font));
  bool with_icon = true;
  const lv_font_t *tf = hero_font;
  for (int step = 0; step < 3; ++step) {
    with_icon = step == 0;
    tf = step < 2 ? hero_font : (watch_value_font ? watch_value_font : hero_font);
    if (right - card_pad - (with_icon ? line_of(big_icon) + gi : 0) - text_width(now, tf) - gi >= words_min) break;
  }
  const int hero_y = best.beside ? (now_h - hero) / 2 - card_pad : 0;
  int xx = card_pad;
  if (with_icon) {
    const int ih = line_of(big_icon);
    auto *art = weather_chart::create(card);
    kit::place(art, {xx, card_pad + hero_y + (hero - ih) / 2, ih * 5 / 4, ih});
    // The condition's two-tone picture, the one the chart draws for a day, in the largest face.
    weather_chart::Chart c;
    c.icon_only = true;
    c.fonts = weather_fonts();
    c.days.push_back({"", t.available() ? t.state : "exceptional"});
    weather_chart::set(art, std::move(c));
    xx += ih + gi;
  }
  const int tw = text_width(now, tf);
  kit::words(card, now, {.x = xx, .y = card_pad + hero_y + (hero - line_of(tf)) / 2, .w = tw + 2, .font = tf});
  xx += tw + gi;
  const int rw = best.beside ? std::max(0, card_pad + hero_w - xx) : right - xx;
  const lv_font_t *wf = text_width(cond, words_font) <= rw ? words_font : bold;
  // Feels like once: in the line of attributes where the card has it, else as the top card's third line where it fits.
  const bool in_line = !best.beside && best.extra > 0 && best.extra != gi + tiles_h;
  const bool show_feels =
      !in_line && !feels.empty() && text_width(feels, line_font) <= rw && line_of(wf) + 2 * line_of(line_font) <= hero;
  const std::string hl_line = hl;
  const bool show_hl = !hl_line.empty() && text_width(hl_line, line_font) <= rw;
  const int lines = line_of(wf) + (show_hl ? line_of(line_font) : 0) + (show_feels ? line_of(line_font) : 0);
  int ty = card_pad + hero_y + (hero - lines) / 2;
  kit::words(card, cond, {.x = xx, .y = ty, .w = std::max(1, rw), .font = wf});
  ty += line_of(wf);
  if (show_hl) {
    kit::words(card, hl_line, {.x = xx, .y = ty, .w = rw, .font = line_font, .ink = theme::MUTED});
    ty += line_of(line_font);
  }
  if (show_feels) kit::words(card, feels, {.x = xx, .y = ty, .w = rw, .font = line_font, .ink = theme::MUTED});
  if (best.beside) {
    const int cw = std::min(ui::px(150), (inner - hero_w - (n - 1) * ui::px(6)) / n),
              x2 = card_pad + inner - (n * cw + (n - 1) * ui::px(6));
    for (int i = 0; i < n; ++i)
      weather_chip(card, x2 + i * (cw + ui::px(6)), (now_h - weather_chip_h()) / 2, cw, attrs[i]);
  } else if (best.extra == gi + tiles_h && n) {
    const int cw = (inner - (per_row - 1) * ui::px(6)) / per_row;
    for (int i = 0; i < n; ++i)
      weather_chip(card, card_pad + (i % per_row) * (cw + ui::px(6)),
                   card_pad + hero + gi + (i / per_row) * (weather_chip_h() + ui::px(6)), cw, attrs[i]);
  } else if (best.extra > 0)
    kit::words(card, line,
               {.x = card_pad, .y = card_pad + hero + ui::px(4), .w = inner, .font = small, .ink = theme::MUTED});
  // The forecast.
  const int fy = top + now_h + gap, fh = area_h - now_h - gap;
  auto *days = detail_card(pad, fy, area_w, fh);
  int cy = card_pad;
  // The switch stands over the middle of the columns it changes.
  if (best.title) {
    weather_key(days, card_pad + std::max(0, (inner - weather_key_w()) / 2), card_pad, weather_view == 1);
    cy += weather_key_h() + gi;
  }
  if (!x.forecast.size() && !weather_view) {
    kit::words(days, tr(txt::weather_no_forecast),
               {.x = card_pad, .y = cy, .w = inner, .font = small, .ink = theme::MUTED});
  } else weather_chart_object(days, card_pad, cy, inner, fh - cy - card_pad, weather_chart_of(t, weather_view == 1));
  card_shaped(t, picture_card_shape);
}
}  // namespace runtime_tiles
