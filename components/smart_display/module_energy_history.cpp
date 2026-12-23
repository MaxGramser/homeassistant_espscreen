// The energy history on the glass (module energy_history, tier full; docs/ENERGY_HISTORY.md): the full screen a tap on
// the energy card or on a device's tile opens. Its tabs are the house's use, its solar and its devices; under them the
// period's number with what it is made of, the period's bars, and at the bottom the keys that step to the period before
// or after and pick a day, a week, a month or a year. The arithmetic and the words are energy_history.h's; the app
// does the sums (screen_manager/app/energy_history.py) and answers the question the card asks (op "energy").
//
// What it does: it asks, keeps the last few answers (a step back and forth again shows at once), and draws the
// answer that fits the question in the arrangement the room gives (arrange, in energy_history.h). The bars are one
// object that paints in its draw event, as the live energy card is, however many there are. A finger on the bars shows
// the bucket under it in the number's place until it lifts, as the history card does.
//
// Compiled on its own, as module_todo.cpp is: every header of this component lands in main.cpp, and on Xtensa the
// literal pool of one object file must stay within reach of all of its code (page_receiver.cpp says how that broke).
#define SD_GLOBALS_ELSEWHERE  // the globals of the headers are main.cpp's (sd_global.h)
#ifndef ESP_SCREEN_HOST
#include "esphome/core/defines.h"
#include "esphome/core/log.h"
#endif
#ifdef SD_MOD_ENERGY_HISTORY
#include "runtime_tiles.h"
#include "module_energy_history.h"
#include "tile_icon.h"

#include <unordered_map>

namespace energy_history_view {
namespace rt = runtime_tiles;
namespace eh = energy_history;
namespace txt = screen_text::txt;
using screen_text::fill;

// ---- What the card asks, and what it was told
static eh::Ask ask;
static eh::Ask panel_ask;                // the devices beside a big glass's graph
static std::vector<std::string> groups;  // the groups opened on the way here, for the back key
static bool device_from_list = false;    // a device opened from the list goes back to it
static eh::Ask list_ask;                 // ... the list it came from
static std::string title_name;           // the device's or the group's name while its answer is on its way
struct Kept {
  std::shared_ptr<const eh::Data> data;
  uint32_t came_ms, came_at;  // when it came: on the screen's own clock, and the time of day (unix)
};

static std::vector<Kept> kept;             // the last answers, newest last
static uint8_t house_tabs = eh::TABS_ALL;  // the tabs the house has, from the last answer (`tb`)
constexpr size_t KEPT = 6;
static uint32_t asked_at = 0;
static lv_timer_t *again = nullptr;  // looks every ten seconds, while the card is open, whether to ask (again)

// ---- What a finger changes while the card is open
struct Open {
  lv_obj_t *root = nullptr, *chart = nullptr, *label = nullptr, *number = nullptr, *unit = nullptr,
           *legend_root = nullptr;
  std::vector<lv_obj_t *> legend_values;
  std::shared_ptr<const eh::Data> data, panel;  // held while the card shows them: a row's tap reads its device
  eh::Scale scale;
  int finger = -1;
  bool late = false;                       // an answer came under the finger: drawn once it lifts
  int plot_x = 0, plot_w = 0, plot_h = 0;  // in the chart object
  int zero = 0;                            // the line bars stand on, from the plot's top (below it: what went in)
  bool stacked_legend = false;
  bool bare_legend = false;  // the legend's values without their unit: a line with it did not fit (the number says kWh)
  bool panel_legend = false;  // the big glass's panel is the legend: its lines are the values a finger changes
  std::vector<lv_obj_t *> period_only;  // Storage's panel lines that say the whole period: hidden under a finger
  std::string label_words;  // the words over the number without a finger: the period, and Storage's state where it fits
};

static Open shown;

static bool visible() {
  return rt::detail_root && !lv_obj_has_flag(rt::detail_root, LV_OBJ_FLAG_HIDDEN) &&
         rt::detail_index == rt::SENSOR_DETAIL && rt::detail_sensor.entity == ENTITY;
}

static const Kept *kept_for(const eh::Ask &a) {
  for (auto it = kept.rbegin(); it != kept.rend(); ++it)
    if (a.answered_by(*it->data) && eh::same_day(it->came_at, rt::now_epoch(), it->data->offset)) return &*it;
  return nullptr;
}

static std::shared_ptr<const eh::Data> answer_to(const eh::Ask &a) {
  const Kept *k = kept_for(a);
  return k ? k->data : nullptr;
}

// Nothing is known of it, or what is known is no longer news.
static bool to_ask(const eh::Ask &a) {
  const Kept *k = kept_for(a);
  return !k || !eh::fresh(k->came_ms, esphome::millis());
}

static void send(const eh::Ask &a) {
  rt::library_event("esphome.screen_energy", {{"what", eh::WHAT_WORDS[a.what]},
                                              {"span", eh::SPAN_WORDS[a.span]},
                                              {"back", std::to_string(a.back)},
                                              {"id", a.id},
                                              {"page", std::to_string(a.page)},
                                              {"per", std::to_string(a.per)}});
}

static bool wants_panel();
// The panel's list of devices: Usage and Solar have one; Storage's panel is the batteries' own.
static bool wants_devices() { return wants_panel() && ask.what != eh::STORAGE; }
static void rebuild();
static void ask_again(lv_timer_t *);
static bool anything_to_ask() { return to_ask(ask) || (wants_devices() && to_ask(panel_ask)); }

static void watch() {
  if (!again) again = lv_timer_create(ask_again, 10000, nullptr);
  else lv_timer_reset(again);
}

// Asks for what the card stands on (and the devices of its panel) unless a fresh answer is kept.
static void request() {
  if (to_ask(ask)) send(ask);
  if (wants_devices() && to_ask(panel_ask)) send(panel_ask);
  asked_at = esphome::millis();
  watch();
}

static void ask_again(lv_timer_t *) {
  if (!visible()) {
    lv_timer_delete(again);
    again = nullptr;
    return;
  }
  if (shown.finger >= 0) return;
  if (shown.late) rebuild();
  else if (anything_to_ask()) request();
}

// Where a key stands on the glass, for the render harness's taps (tools/render/energy_history.py); nothing on a screen.
// Only noted while the card is built, and told once it is whole (tell_layout): a layout in the middle of the build
// would give the host sizes a screen does not have yet. The span keys' words took their key's width before LVGL had
// laid the key out: on the glass that width is 0 and the words stood as dots, which the host never showed (2026-12-07).
#if defined(USE_HOST) || defined(ESP_SCREEN_HOST)
static std::vector<std::pair<std::string, lv_obj_t *>> told;
static void tell(const std::string &name, lv_obj_t *o) { told.emplace_back(name, o); }
// And what the card laid out, for the harness's audit: every word with the box its letters take (`T`), and every card,
// key and capsule (`B`, a box a finger or a word stands on), so a word over a word, a word half on a card, or a part
// past the glass is found in every shot, and a word cut short shows its dots.
static void walk_layout(lv_obj_t *o, int parent) {
  static int next = 0;
  if (parent < 0) next = 0;
  const uint32_t count = lv_obj_get_child_count(o);
  for (uint32_t i = 0; i < count; ++i) {
    lv_obj_t *c = lv_obj_get_child(o, int32_t(i));
    if (lv_obj_has_flag(c, LV_OBJ_FLAG_HIDDEN)) continue;
    const int id = ++next;
    lv_area_t a;
    lv_obj_get_coords(c, &a);
    if (lv_obj_check_type(c, &lv_label_class)) {
      const char *words = lv_label_get_text(c);
      const lv_font_t *font = lv_obj_get_style_text_font(c, LV_PART_MAIN);
      lv_point_t size;
      lv_text_get_size(&size, words, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
      const int w = std::min(int(size.x), int(a.x2 - a.x1 + 1));
      const auto align = lv_obj_get_style_text_align(c, LV_PART_MAIN);
      int x1 = a.x1;
      if (align == LV_TEXT_ALIGN_RIGHT) x1 = a.x2 + 1 - w;
      else if (align == LV_TEXT_ALIGN_CENTER) x1 = (a.x1 + a.x2 + 1 - w) / 2;
      ESP_LOGI("energy", "energy-layout: T %d %d %d,%d,%d,%d [%s]", id, parent, x1, int(a.y1), x1 + w - 1, int(a.y2),
               words);
    } else if (a.x2 - a.x1 >= ui::px(30) && a.y2 - a.y1 >= ui::px(30)) {
      // `B` a box that shows (a ground or a rim), `K` a place a finger can tap that shows nothing of its own.
      const bool shows = lv_obj_get_style_bg_opa(c, LV_PART_MAIN) > LV_OPA_TRANSP ||
                         lv_obj_get_style_border_width(c, LV_PART_MAIN) > 0;
      const char *kind = shows ? "B" : lv_obj_has_flag(c, LV_OBJ_FLAG_CLICKABLE) ? "K" : nullptr;
      if (kind)
        ESP_LOGI("energy", "energy-layout: %s %d %d %d,%d,%d,%d", kind, id, parent, int(a.x1), int(a.y1), int(a.x2),
                 int(a.y2));
    }
    walk_layout(c, id);
  }
}

static void tell_layout(lv_obj_t *root) {
  lv_obj_update_layout(root);
  for (const auto &[name, o] : told) {
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    ESP_LOGI("energy", "energy-history: %s at %d,%d", name.c_str(), int((a.x1 + a.x2) / 2), int((a.y1 + a.y2) / 2));
  }
  told.clear();
  ESP_LOGI("energy", "energy-layout: begin %d %d", int(lv_obj_get_width(root)), int(lv_obj_get_height(root)));
  walk_layout(root, -1);
  ESP_LOGI("energy", "energy-layout: end");
}
#else
static void tell(const std::string &, lv_obj_t *) {}
static void tell_layout(lv_obj_t *) {}
#endif

// Built again through show_detail, which empties the overlay first.
static void rebuild() {
  if (visible()) rt::show_detail(rt::SENSOR_DETAIL);
}

void start(eh::What what, const std::string &id, const std::string &name) {
  asked_at = esphome::millis() - 10000;  // a card that opens asks at once
  ask = eh::Ask{};
  ask.what = what;
  ask.id = id;
  groups.clear();
  device_from_list = false;
  title_name = name;
  rt::open_sensor_detail(ENTITY, name, "", "");
}

void receive(std::shared_ptr<const eh::Data> data) {
  if (!data) return;
  house_tabs = data->tabs;
  const auto same = [&](const Kept &k) {
    return k.data->what == data->what && k.data->span == data->span && k.data->back == data->back &&
           k.data->id == data->id && k.data->page == data->page;
  };
  kept.erase(std::remove_if(kept.begin(), kept.end(), same), kept.end());
  kept.push_back({data, esphome::millis(), rt::now_epoch()});
  if (kept.size() > KEPT) kept.erase(kept.begin());
  // Drawn when it is what the card shows, once no finger reads its bars; an answer to an earlier question waits in
  // `kept`.
  if (!visible() || !(ask.answered_by(*data) || (wants_devices() && panel_ask.answered_by(*data)))) return;
  if (shown.finger >= 0) shown.late = true;
  else rebuild();
}

// ---- Keys
static void go(const eh::Ask &next) {
  ask = next;
  request();
  rebuild();
}

static void back_key(lv_event_t *) {
  if (ask.what == eh::DEVICES && !groups.empty()) {
    eh::Ask up = ask;
    up.id = groups.back();
    groups.pop_back();
    up.page = 0;
    go(up);
    return;
  }
  if (ask.what == eh::DEVICE && device_from_list) {
    device_from_list = false;
    eh::Ask list = list_ask;
    list.span = ask.span;
    list.back = ask.back;
    go(list);
    return;
  }
  rt::hide_detail();
}

static void tab_key(lv_event_t *e) {
  eh::Ask next = ask;
  next.what = eh::What(uintptr_t(lv_event_get_user_data(e)));
  next.id.clear();
  next.page = 0;
  groups.clear();
  go(next);
}

static void span_key(lv_event_t *e) {
  eh::Ask next = ask;
  next.span = eh::Span(uintptr_t(lv_event_get_user_data(e)));
  next.back = 0;
  next.page = 0;
  go(next);
}

static void step_key(lv_event_t *e) {
  const bool earlier = uintptr_t(lv_event_get_user_data(e)) == 0;
  if (!earlier && ask.back == 0) return;
  if (earlier && ask.back >= eh::max_back(ask.span)) return;
  eh::Ask next = ask;
  next.back = uint16_t(earlier ? ask.back + 1 : ask.back - 1);
  next.page = 0;
  go(next);
}

static void page_key(lv_event_t *e) {
  const bool down = uintptr_t(lv_event_get_user_data(e)) == 1;
  if (!shown.data) return;
  if (down ? shown.data->page + 1 >= shown.data->pages : shown.data->page == 0) return;
  eh::Ask next = ask;
  next.page = uint8_t(down ? ask.page + 1 : ask.page - 1);
  go(next);
}

static void row_key(lv_event_t *e) {
  auto *row = static_cast<const eh::Row *>(lv_event_get_user_data(e));
  if (!row || row->color == 255) return;  // Untracked has no device
  if (row->inside) {
    groups.push_back(ask.id);
    eh::Ask next = ask;
    next.id = row->entity;
    next.page = 0;
    title_name = row->name;
    go(next);
    return;
  }
  list_ask = ask;
  device_from_list = true;
  eh::Ask next = ask;
  next.what = eh::DEVICE;
  next.id = row->entity;
  next.page = 0;
  title_name = row->name;
  go(next);
}

// ---- Painting
static lv_color_t paint(const eh::Layer &l) {
  switch (l.paint) {
    case eh::P_SOLAR: return theme::color(theme::ENERGY_SOLAR);
    case eh::P_BATTERY: return theme::color(theme::ENERGY_BATTERY_OUT);
    case eh::P_RETURN: return theme::color(theme::ENERGY_RETURN);
    case eh::P_BATTERY_IN: return theme::color(theme::ENERGY_BATTERY_IN);
    case eh::P_HOME: return theme::color(theme::ACCENT);
    case eh::P_DEVICE: return theme::color(theme::Role(theme::CHART_1 + std::min<int>(l.device, 8)));
    default: return theme::color(theme::ENERGY_GRID);
  }
}

static lv_color_t row_color(const eh::Row &r) {
  return r.color == 255 ? theme::color(theme::ENERGY_REST)
                        : theme::color(theme::Role(theme::CHART_1 + std::min<int>(r.color, 8)));
}

static void fill_rect(lv_layer_t *layer, int x1, int y1, int x2, int y2, lv_color_t color, lv_opa_t opa, int radius) {
  if (x2 < x1 || y2 < y1) return;
  lv_draw_rect_dsc_t dsc;
  lv_draw_rect_dsc_init(&dsc);
  dsc.bg_color = color;
  dsc.bg_opa = opa;
  dsc.radius = radius;
  lv_area_t box = {int32_t(x1), int32_t(y1), int32_t(x2), int32_t(y2)};
  lv_draw_rect(layer, &dsc, &box);
}

static void line(lv_layer_t *layer, float x1, float y1, float x2, float y2, lv_color_t color, int width) {
  lv_draw_line_dsc_t d;
  lv_draw_line_dsc_init(&d);
  d.color = color;
  d.width = width;
  d.round_start = d.round_end = 1;
  d.p1 = {(lv_value_precise_t) x1, (lv_value_precise_t) y1};
  d.p2 = {(lv_value_precise_t) x2, (lv_value_precise_t) y2};
  lv_draw_line(layer, &d);
}

// The bars, the line across and the base, in one object. What went into a battery stands below the base (Storage), on
// the same kWh to a pixel, and the batteries' charge is a line over the bars from 0 at the foot to 100 % at the top.
struct ChartPainter {
  lv_layer_t *layer;
  const eh::Data &d;
  const lv_area_t at;
  const int left = at.x1 + shown.plot_x, base = at.y1 + shown.zero, w = shown.plot_w, h = shown.plot_h;
  const float per_kwh = float(shown.zero) / shown.scale.top, slot = float(w) / d.n;
  const int bar_w = std::max(2, int(slot *(d.span == eh::WEEK ? 0.46f : d.span == eh::MONTH ? 0.58f : 0.62f)));
  const int radius = std::min(std::max(1, bar_w / 4), ui::px(4));

  int high(float kwh) const { return int(std::lround(kwh * per_kwh)); }

  // The lines across at a round value above the base and below it, and the base.
  void across(int y, theme::Role role) const {
    fill_rect(layer, left, y, left + w - 1, y, theme::color(role), LV_OPA_COVER, 0);
  }
  void grid() const {
    if (shown.scale.line > 0) across(base - high(shown.scale.line), theme::GRID);
    const int below = base + high(shown.scale.line_below);
    if (shown.scale.line_below > 0 && below < at.y1 + h) across(below, theme::GRID);
    across(base, theme::LINE);
  }

  // A layer's value in a bar, 0 where it has none there.
  float value(size_t l, int i) const {
    const auto &s = d.series[l];
    return i < int(s.size()) && std::isfinite(s[i]) && s[i] > 0 ? s[i] : 0;
  }
  // One bar: its layers from the base up, the top one rounded at its top only, and what went in from the base down,
  // rounded at its foot.
  void bar(int i) const {
    const int x1 = left + int(slot * i + (slot - bar_w) / 2), x2 = x1 + bar_w - 1;
    const lv_opa_t opa = shown.finger < 0 || shown.finger == i ? LV_OPA_COVER : LV_OPA_30;
    int last = -1;
    for (size_t l = 0; l < d.series.size(); ++l)
      if (!d.below(l) && value(l, i) > 0) last = int(l);
    float sum = 0, depth = 0;
    int y = base, foot = base + 1;
    for (size_t l = 0; l < d.series.size(); ++l) {
      const float v = value(l, i);
      if (v <= 0) continue;
      const lv_color_t c = paint(d.layers[l]);
      if (d.below(l)) {
        depth += v;
        const int to = base + high(depth);
        if (to <= foot) continue;
        const bool round = to - foot > radius;
        fill_rect(layer, x1, foot, x2, to, c, opa, round ? radius : 0);
        if (round) fill_rect(layer, x1, foot, x2, foot + radius, c, opa, 0);
        foot = to + 1;
        continue;
      }
      sum += v;
      const int to = base - high(sum);
      if (to >= y) continue;
      const bool round = int(l) == last && y - to > radius;
      fill_rect(layer, x1, to, x2, y - 1, c, opa, round ? radius : 0);
      if (round) fill_rect(layer, x1, y - radius, x2, y - 1, c, opa, 0);
      y = to;
    }
    // What the sun is expected to make in the hours still to come, behind and above what it made.
    if (i >= int(d.forecast.size()) || !std::isfinite(d.forecast[i]) || d.forecast[i] <= sum) return;
    const int to = base - high(d.forecast[i]);
    if (to < y)
      fill_rect(layer, x1, to, x2, y - 1, theme::color(theme::ENERGY_SOLAR), lv_opa_t(opa * 70 / 255),
                y - to > radius ? radius : 0);
  }

  // ---- The charge: a line through each bucket's mean, on a ground of the card so it reads over the bars, a ring at
  // the bucket under the finger (or now), and today a dotted line from now to full (or empty) at the power of now.
  struct Point {
    float x, y;
  };
  const int line_w = std::max(2, (ui::px(5) + 1) / 2);
  Point point(int i, float soc) const {
    return {float(left) + slot * (i + 0.5f), float(at.y1) + (1.0f - std::clamp(soc, 0.0f, 100.0f) / 100.0f) * h};
  }
  void charge() const {
    if (d.charge.empty()) return;
    int mark = shown.finger;
    float soc = mark >= 0 ? d.charge_at(mark) : NAN;
    if (mark < 0 && eh::today(d) && std::isfinite(d.soc_now)) {
      mark = d.now;
      soc = d.soc_now;
    }
    const bool marked = mark >= 0 && std::isfinite(soc);
    charge_line(marked && shown.finger < 0 ? mark : -1, soc);
    if (!marked) return;
    if (shown.finger < 0) dotted_on(point(mark, soc));
    ring(point(mark, soc));
  }
  // Every piece of the line, from mean to mean and today from the last mean to now's charge (`now`, -1 for none): all
  // their grounds first and then the line, so no ground covers the end of the piece before it where two meet.
  void charge_line(int now, float soc) const {
    std::vector<std::pair<Point, Point>> pieces;
    for (int i = 0; i + 1 < d.n && i + 1 < int(d.charge.size()); ++i)
      if (std::isfinite(d.charge[i]) && std::isfinite(d.charge[i + 1]))
        pieces.push_back({point(i, d.charge[i]), point(i + 1, d.charge[i + 1])});
    if (now > 0 && std::isfinite(d.charge_at(now - 1)))
      pieces.push_back({point(now - 1, d.charge_at(now - 1)), point(now, soc)});
    const auto all = [&](theme::Role role, int width) {
      for (const auto &[a, b] : pieces) line(layer, a.x, a.y, b.x, b.y, theme::color(role), width);
    };
    all(theme::CARD, line_w + std::max(2, ui::px(4)));
    all(theme::INK, line_w);
  }
  // On to full, or to empty, where the batteries go at the power of now.
  void dotted_on(const Point &from) const {
    const uint32_t until = d.full_at ? d.full_at : d.empty_at;
    if (!until || d.span != eh::DAY) return;
    const float hours = float(int64_t(until) - int64_t(d.t0)) / 3600.0f;
    const Point to{std::min(float(left + w - 1), float(left) + slot * hours), point(0, d.full_at ? 100.0f : 0.0f).y};
    const float len = std::hypot(to.x - from.x, to.y - from.y), one = std::max(1.0f, len);
    const float step_x = (to.x - from.x) / one, step_y = (to.y - from.y) / one;
    const int dot = line_w;
    for (float t = dot * 3; t < len; t += dot * 3) {
      const int x = int(from.x + step_x * t), y = int(from.y + step_y * t);
      fill_rect(layer, x - dot / 2, y - dot / 2, x + dot / 2, y + dot / 2, theme::color(theme::INK), LV_OPA_60,
                LV_RADIUS_CIRCLE);
    }
  }
  void ring(const Point &p) const {
    lv_draw_rect_dsc_t dsc;
    lv_draw_rect_dsc_init(&dsc);
    dsc.bg_color = theme::color(theme::CARD);
    dsc.radius = LV_RADIUS_CIRCLE;
    dsc.border_color = theme::color(theme::INK);
    dsc.border_width = std::max(2, ui::px(3));
    const int r = std::max(4, ui::px(6));
    const lv_area_t box = {int32_t(p.x - r), int32_t(p.y - r), int32_t(p.x + r), int32_t(p.y + r)};
    lv_draw_rect(layer, &dsc, &box);
  }
};

static void draw(lv_event_t *e) {
  auto *obj = static_cast<lv_obj_t *>(lv_event_get_current_target(e));
  if (!shown.data || obj != shown.chart) return;
  if (shown.data->n == 0 || shown.plot_w <= 0 || shown.plot_h <= 0 || shown.zero <= 0) return;
  lv_area_t at;
  lv_obj_get_coords(obj, &at);
  const ChartPainter p{lv_event_get_layer(e), *shown.data, at};
  p.grid();
  for (int i = 0; i < p.d.n; ++i) p.bar(i);
  p.charge();
}

static void show_finger(int finger);
static void touch(lv_event_t *e) {
  const auto code = lv_event_get_code(e);
  if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
    show_finger(-1);
    if (shown.late && again) lv_timer_ready(again);
    return;
  }
  if (!shown.data || shown.data->n == 0) return;
  lv_point_t p;
  lv_indev_get_point(lv_indev_active(), &p);
  lv_area_t a;
  lv_obj_get_coords(shown.chart, &a);
  const int x = p.x - a.x1 - shown.plot_x;
  if (x < 0 || x >= shown.plot_w) return;
  int i = x * shown.data->n / std::max(1, shown.plot_w);
  i = std::clamp(i, 0, shown.data->n - 1);
  if (!std::isfinite(shown.data->bucket(i))) return;
  show_finger(i);
}

static std::string number_of(const eh::Data &d, int finger) {
  // Storage's charge is a whole percent; every other number is kWh as Home Assistant writes energy.
  if (eh::headline_percent(d, finger)) return history_view::number(std::round(eh::headline(d, finger)), 0, "");
  return eh::kwh(eh::headline(d, finger), false);
}

static std::string unit_of(const eh::Data &d, int finger) { return eh::headline_percent(d, finger) ? "%" : "kWh"; }
// The period, and on Storage what the batteries do now (charging, discharging) or what the number is (discharged).
static std::string period_words(const eh::Data &d) {
  const std::string state = eh::storage_state(d);
  return eh::period_label(d) + (state.empty() ? "" : " \u00B7 " + state);
}

static void place_unit() {
  if (!shown.number || !shown.unit) return;
  lv_obj_update_layout(shown.number);
  lv_obj_set_x(shown.unit, lv_obj_get_x(shown.number) + lv_obj_get_width(shown.number) + ui::px(6));
}

// A legend's value without its unit ("4.58 kWh" is "4.58", "2.32 kWh · Sat 1" is "2.32 · Sat 1"), for a legend whose
// lines do not fit with it: the number above it says kWh, as the header of the devices' rows does.
static std::string bare(std::string value) {
  const auto at = value.find(" kWh");
  if (at != std::string::npos) value.erase(at, 4);
  return value;
}

// A source's line in the big glass's panel: its kWh and its share of the period's, or under a finger of that bucket's.
static std::string share_line(const eh::Data &d, const eh::Legend &item, int finger) {
  float sum = 0, mine = 0;
  for (size_t l = 0; l < d.layers.size(); ++l) {
    float v = l < d.totals.size() ? d.totals[l] : 0;
    if (finger >= 0 && l < d.series.size() && finger < int(d.series[l].size())) v = d.series[l][finger];
    v = std::isfinite(v) ? std::max(0.0f, v) : 0.0f;
    sum += v;
    if (int(l) == item.layer) mine = v;
  }
  if (sum <= 0 || item.layer < 0) return item.value;
  return item.value + " \u00B7 " + std::to_string(int(std::lround(100 * mine / sum))) + " %";
}

static void show_finger(int finger) {
  if (!shown.data || finger == shown.finger) return;
  shown.finger = finger;
  const bool h24 = screen_settings::current.clock_24h != 0;
  const eh::Data &d = *shown.data;
  if (shown.label)
    lv_label_set_text(shown.label, (finger < 0 ? shown.label_words : eh::bucket_label(d, finger, h24)).c_str());
  if (shown.number) lv_label_set_text(shown.number, number_of(d, finger).c_str());
  if (shown.unit) lv_label_set_text(shown.unit, unit_of(d, finger).c_str());
  place_unit();
  const auto items = eh::legend(d, finger, h24);
  for (size_t i = 0; i < shown.legend_values.size() && i < items.size(); ++i) {
    const std::string value = shown.bare_legend ? bare(items[i].value) : items[i].value;
    const std::string text = shown.panel_legend
                                 ? (d.what == eh::STORAGE ? items[i].value : share_line(d, items[i], finger))
                             : shown.stacked_legend ? value
                                                    : items[i].name + " " + value;
    lv_label_set_text(shown.legend_values[i], text.c_str());
  }
  for (auto *o : shown.period_only) {
    if (finger >= 0) lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
  }
  if (shown.chart) lv_obj_invalidate(shown.chart);
}

// ---- Small builders
// A font's line height as an int: LVGL gives an int32_t, which is a long on the ESP32's Xtensa and an int on a PC, and
// std::min and std::max take one type.
static int line_h(const lv_font_t *font) { return int(lv_font_get_line_height(font)); }
// A key to what is next (a period, a page of devices), on the page itself; faint and still where there is nothing more.
static lv_obj_t *step_to(lv_obj_t *parent, const kit::Rect &at, const char *icon, bool more, lv_event_cb_t cb,
                         uintptr_t user) {
  kit::Tone tone = kit::PAPER;
  if (!more) tone.ink = theme::CHEVRON;
  return kit::key(parent, {.at = at,
                           .icon = icon,
                           .tone = tone,
                           .reach = overlay_card::grown(at.h),
                           .enabled = more,
                           .on_tap = cb,
                           .user = reinterpret_cast<void *>(user)});
}

static int width_of(const std::string &s, const lv_font_t *font) { return rt::text_width(s, font); }

constexpr const char *CHEVRON_LEFT = "\U000F0141", *CHEVRON_RIGHT = "\U000F0142", *CHEVRON_UP = "\U000F0143",
                     *CHEVRON_DOWN = "\U000F0140";

static bool wants_panel() {
  const int w = overlay_card::content_width(overlay_card::graph), h = overlay_card::screen_height();
  const auto arrangement = eh::arrange(w, h, ui::mm(160));
  return (arrangement == eh::PANEL || arrangement == eh::PANEL_TALL) &&
         (ask.what == eh::USAGE || ask.what == eh::SOLAR || ask.what == eh::STORAGE);
}

// The rows of the devices: an icon where there is room, the name, the devices inside it, the number and a bar as long
// as its share of the biggest. A tap opens the device, or the devices inside it.
static void rows(lv_obj_t *root, const eh::Data &d, int x, int y, int w, int h, int count) {
  if (d.rows.empty() || count <= 0) return;
  const lv_font_t *name_font = rt::label_font ? rt::label_font : rt::detail_font;
  const lv_font_t *value_font = rt::control_font ? rt::control_font : rt::detail_font;
  const lv_font_t *small = rt::small_font ? rt::small_font : rt::detail_font;
  const lv_font_t *icons = rt::mini_icon_font;
  const int row_h = h / count, icon = std::min(row_h - ui::px(12), ui::px(34)), gap = ui::px(12),
            bar_h = std::max(3, ui::px(6));
  // What a row gives up when it is narrow, in this order: its icon, then the unit after its number.
  int need = 0;
  for (const auto &r : d.rows)
    need = std::max(
        need,
        width_of(r.name, name_font) + width_of(eh::kwh(r.value), value_font) + ui::px(24) +
            (r.inside ? width_of(screen_text::plural(screen_text::txt::energy_history_inside, r.inside), small) : 0));
  const bool with_icons = icons && need + icon + gap <= w;
  const bool units = need <= w || with_icons;
  const float biggest = std::max(d.biggest, 0.0001f);
  for (size_t i = 0; i < d.rows.size() && int(i) < count; ++i) {
    const eh::Row &r = d.rows[i];
    const int ry = y + int(i) * row_h;
    auto *hit = kit::box(root, {{x, ry, w, row_h}, theme::CARD, ui::px(8)});
    lv_obj_set_style_bg_opa(hit, LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_opa(hit, LV_OPA_COVER, LV_STATE_PRESSED);
    lv_obj_set_style_bg_color(hit, theme::color(theme::CARD_PRESSED), LV_STATE_PRESSED);
    lv_obj_add_flag(hit, LV_OBJ_FLAG_CLICKABLE);
    kit::taps(hit, row_key, const_cast<eh::Row *>(&r));
    tell("row-" + r.entity, hit);
    int tx = x;
    const lv_color_t color = row_color(r);
    if (with_icons) {
      auto *disc = kit::box(root, {{x, ry + (row_h - icon) / 2, icon, icon}, theme::CARD, LV_RADIUS_CIRCLE});
      lv_obj_set_style_bg_color(disc, color, 0);
      lv_obj_set_style_bg_opa(disc, LV_OPA_20, 0);
      const std::string glyph = tile_icon::utf8(r.icon ? r.icon : 0xF140B);  // mdi:flash
      if (rt::font_has(icons, glyph)) {
        auto *g = lv_label_create(disc);
        lv_obj_set_style_text_font(g, icons, 0);
        lv_obj_set_style_text_color(g, color, 0);
        lv_label_set_text(g, glyph.c_str());
        lv_obj_center(g);
      }
      tx += icon + gap;
    }
    const int tw = x + w - tx;
    const std::string value = units ? eh::kwh(r.value) : eh::kwh(r.value, false);
    const int vw = width_of(value, value_font) + 2;
    const int line = line_h(name_font);
    const int ty = ry + (row_h - line - bar_h - ui::px(6)) / 2;
    kit::words(root, value,
               {.x = x + w - vw,
                .y = ty + line - line_h(value_font),
                .w = vw,
                .font = value_font,
                .ink = theme::MUTED,
                .align = LV_TEXT_ALIGN_RIGHT});
    const int nw = std::min(width_of(r.name, name_font) + 2, tw - vw - ui::px(8));
    kit::words(root, r.name, {.x = tx, .y = ty, .w = nw, .font = name_font});
    if (r.inside) {
      const std::string inside =
          units ? screen_text::plural(screen_text::txt::energy_history_inside, r.inside) : std::to_string(r.inside);
      const int cx = tx + nw + ui::px(8), cw = x + w - vw - ui::px(8) - cx;
      if (cw > 0)
        kit::words(root, inside,
                   {.x = cx, .y = ty + line - line_h(small), .w = cw, .font = small, .ink = theme::SUBTLE});
    }
    const int bw = std::max(bar_h, int((tw) *std::min(1.0f, r.value / biggest)));
    auto *bar = kit::box(root, {{tx, ty + line + ui::px(6), bw, bar_h}, theme::CARD, bar_h / 2});
    lv_obj_set_style_bg_color(bar, color, 0);
  }
}

// ---- The card
// A big glass's panel on Storage: the batteries as a shape filled as far as they are charged, with what they hold and
// what they do now; what went in (from the sun, from the grid) and what came out (to the house, to the grid) with their
// shares; what that covered of the house's use, the cycles and, for a month or a year, out over in; each battery when
// there are more. The two totals are the legend a finger changes; the lines that say the whole period hide under it.
struct StoragePanel {
  lv_obj_t *root;
  const eh::Data &d;
  const int left, w;                    // the panel's content
  int y;                                // where the next part starts
  const int foot;                       // where its content ends
  const lv_font_t *title, *word, *big;  // a heading, the lines, the charge
  const bool h24 = screen_settings::current.clock_24h != 0;
  const int word_h = line_h(word), edge = ui::px(18), half = w / 2 + edge;

  static std::string percent(float v) {
    return history_view::number(std::round(v), 0, "") + screen_text::percent_sign();
  }
  bool room_for(int h) const { return y + h < foot; }

  // A line of words, or the value at the right of it.
  lv_obj_t *say(const std::string &text, kit::Colour ink = theme::INK) {
    return kit::words(root, text, {.x = left, .y = y, .w = w, .font = word, .ink = ink});
  }
  lv_obj_t *name(const std::string &text, int indent = 0, kit::Colour ink = theme::INK) {
    return kit::words(root, text, {.x = left + indent, .y = y, .w = half, .font = word, .ink = ink});
  }
  lv_obj_t *value(const std::string &text, kit::Colour ink = theme::INK) {
    return kit::words(
        root, text,
        {.x = left + half - edge, .y = y, .w = half - edge, .font = word, .ink = ink, .align = LV_TEXT_ALIGN_RIGHT});
  }
  void heading(const char *text, int below) {
    kit::words(root, text, {.x = left, .y = y, .w = w, .font = title});
    y += line_h(title) + below;
  }

  // The battery itself, filled as far as it is charged, with the charge on the fill where it is wide enough to hold the
  // number and after it where it is not.
  void shape() {
    const int bw = w - ui::px(10), bh = std::max(line_h(big) + ui::px(16), ui::px(56)), in = ui::px(5);
    auto *shell = kit::box(root, {{left, y, bw, bh}, theme::CARD, ui::px(14)});
    lv_obj_set_style_border_width(shell, std::max(2, ui::px(2)), 0);
    lv_obj_set_style_border_color(shell, theme::color(theme::INK), 0);
    kit::box(root, {{left + bw + ui::px(2), y + bh / 2 - ui::px(11), ui::px(6), ui::px(22)}, theme::INK, ui::px(3)});
    const int filled = std::max(ui::px(12), int((bw - ui::px(10)) * std::clamp(d.soc_now, 0.0f, 100.0f) / 100.0f));
    kit::box(root, {{left + in, y + in, filled, bh - ui::px(10)}, theme::ENERGY_BATTERY_OUT, ui::px(10)});
    const std::string soc = percent(d.soc_now);
    const int soc_w = width_of(soc, big) + 2;
    const bool inside = filled >= soc_w + ui::px(24);
    kit::words(root, soc,
               {.x = inside ? left + ui::px(16) : left + in + filled + ui::px(12),
                .y = y + (bh - line_h(big)) / 2,
                .w = soc_w,
                .font = big,
                .ink = inside ? theme::ON_ACCENT : theme::INK});
    y += bh + ui::px(12);
  }
  // What they hold and do: "6.2 of 10 kWh · Charging 1.4 kW".
  std::string doing() const {
    std::string out;
    if (std::isfinite(d.capacity))
      out = fill(fill(txt::energy_history_of, "stored", eh::kwh(d.soc_now / 100.0f * d.capacity, false)), "capacity",
                 eh::kwh(d.capacity));
    const std::string state = eh::storage_state(d);
    if (state.empty()) return out;
    out += (out.empty() ? "" : " · ") + state;
    if (std::isfinite(d.power)) out += " " + history_view::number(std::fabs(d.power) / 1000.0f, 1, "kW");
    return out;
  }
  void now() {
    if (!eh::today(d) || !std::isfinite(d.soc_now)) return;
    shape();
    if (const std::string line = doing(); !line.empty()) {
      say(line, theme::MUTED);
      y += word_h + ui::px(4);
    }
    if (const std::string until = eh::storage_until(d, h24); !until.empty()) {
      say(until);
      y += word_h;
    }
    y += ui::px(20);
  }

  // What went in, or what came out: the total, a bar of its two parts, and each part with its share.
  struct Part {
    uint16_t name;
    float value;
    theme::Role role;
    bool known() const { return std::isfinite(value); }
    float amount() const { return known() ? std::max(0.0f, value) : 0.0f; }
  };
  void section(const eh::Legend &whole, const Part (&parts)[2]) {
    name(whole.name);
    shown.legend_values.push_back(value(whole.value));
    y += word_h + ui::px(8);
    const float total = parts[0].amount() + parts[1].amount();
    bar(parts, total);
    for (const auto &p : parts)
      if (p.known()) share(p, total);
    y += ui::px(16);
  }
  void bar(const Part (&parts)[2], float total) {
    const int h = ui::px(10);
    // Nothing went in (or out): the empty track, as a battery's own bar shows it, so the section keeps its shape.
    if (total <= 0) shown.period_only.push_back(kit::box(root, {{left, y, w, h}, theme::GRID, h / 2}));
    int x = left;
    for (const auto &p : parts) {
      const int part_w = total > 0 ? int(w * p.amount() / total) : 0;
      if (part_w > 2) shown.period_only.push_back(kit::box(root, {{x, y, part_w - 2, h}, p.role, h / 2}));
      x += part_w;
    }
    y += h + ui::px(10);
  }
  void share(const Part &p, float total) {
    const int dot = std::max(6, ui::px(10));
    auto *disc = kit::box(root, {{left, y + (word_h - dot) / 2, dot, dot}, p.role, LV_RADIUS_CIRCLE});
    theme::rim(disc, true);
    shown.period_only.push_back(disc);
    shown.period_only.push_back(name(screen_text::tr(p.name), dot * 2, theme::MUTED));
    const std::string of = total > 0 ? " · " + percent(100.0f * p.amount() / total) : "";
    shown.period_only.push_back(value(eh::kwh(p.value) + of));
    y += word_h + ui::px(5);
  }

  // What it covered of the house's use, the cycles, and out over in.
  void facts() {
    if (d.coverage >= 0 && room_for(word_h)) {
      shown.period_only.push_back(say(fill(txt::energy_history_covered, "percent", percent(d.coverage))));
      y += word_h + ui::px(5);
    }
    std::string line;
    if (std::isfinite(d.cycles))
      line = std::string(screen_text::tr(txt::energy_history_cycles)) + " " +
             history_view::number(d.cycles, d.cycles < 10 ? 1 : 0, "");
    if (d.efficiency >= 0)
      line += std::string(line.empty() ? "" : " · ") + screen_text::tr(txt::energy_history_efficiency) + " " +
              percent(d.efficiency);
    if (line.empty() || !room_for(word_h)) return;
    shown.period_only.push_back(say(line, theme::MUTED));
    y += word_h + ui::px(16);
  }

  // Each battery with its charge and what it can hold, where there are more.
  void batteries() {
    if (d.batteries.size() < 2 || !room_for(line_h(title))) return;
    heading(screen_text::tr(txt::energy_history_batteries), ui::px(10));
    const int h = ui::px(8);
    for (const auto &b : d.batteries) {
      if (y + word_h + ui::px(14) > foot) break;
      name(b.name);
      const bool known = std::isfinite(b.soc);
      value((known ? percent(b.soc) : "--") + (std::isfinite(b.capacity) ? " · " + eh::kwh(b.capacity) : ""),
            theme::MUTED);
      y += word_h + ui::px(4);
      kit::box(root, {{left, y, w, h}, theme::GRID, h / 2});
      if (known) {
        const int filled = std::max(h, int(w * std::clamp(b.soc, 0.0f, 100.0f) / 100.0f));
        kit::box(root, {{left, y, filled, h}, theme::ENERGY_BATTERY_OUT, h / 2});
      }
      y += h + ui::px(14);
    }
  }

  void draw() {
    heading(screen_text::tr(txt::energy_history_storage), ui::px(14));
    now();
    const auto totals = eh::legend(d, -1, h24);  // charged, discharged: the totals a finger changes
    if (totals.size() > 0)
      section(totals[0], {{txt::energy_history_from_sun, d.split[0], theme::ENERGY_SOLAR},
                          {txt::energy_history_from_grid, d.split[1], theme::ENERGY_GRID}});
    if (totals.size() > 1)
      section(totals[1], {{txt::energy_history_to_home, d.split[2], theme::ACCENT},
                          {txt::energy_history_to_grid, d.split[3], theme::ENERGY_RETURN}});
    facts();
    batteries();
  }
};

static void storage_panel(lv_obj_t *root, const eh::Data &d, int px, int py, int pw, int ph, const lv_font_t *tab_font,
                          const lv_font_t *word_font, const lv_font_t *big) {
  const int edge = ui::px(18);
  StoragePanel{.root = root,
               .d = d,
               .left = px + edge,
               .w = pw - 2 * edge,
               .y = py + edge,
               .foot = py + ph - edge,
               .title = tab_font,
               .word = word_font,
               .big = big}
      .draw();
}

// The card while it is made: the glass, its fonts, the answer it shows, and the room its parts share.
struct Sheet {
  lv_obj_t *root;
  std::shared_ptr<const eh::Data> data;  // none while the answer is on its way
  std::vector<eh::Legend> items;         // what the period is made of
  // The value font on every glass: the digit fonts (clock, setpoint, display) carry digits and a colon, no decimal
  // mark.
  const lv_font_t *title = rt::label_font ? rt::label_font : rt::detail_font;
  const lv_font_t *words = rt::control_font ? rt::control_font : rt::detail_font;
  const lv_font_t *small = rt::small_font ? rt::small_font : rt::detail_font;
  const lv_font_t *big = rt::watch_value_font ? rt::watch_value_font : rt::detail_font;
  const bool h24 = screen_settings::current.clock_24h != 0;
  const int pad = overlay_card::pad(), gap = ui::px(12);
  const int key = detail_bar::metrics().key;  // the keys of the bar and at the bottom
  kit::Rect glass{0, 0, overlay_card::content_width(overlay_card::graph), overlay_card::screen_height()};
  eh::Arrangement arrangement = eh::arrange(glass.w, glass.h, ui::mm(160));
  kit::Rect main{}, panel{};  // between the bar and the keys: the number and the graph, and a big glass's panel

  int keys_y() const { return glass.h - pad - key; }
  std::string period() const { return data ? period_words(*data) : std::string(); }
  std::string number() const { return data ? number_of(*data, -1) : std::string("--"); }
  std::string unit() const { return data ? unit_of(*data, -1) : std::string("kWh"); }
};

static Sheet plan_sheet(lv_obj_t *root) {
  Sheet s{root, shown.data};
  if (s.data) s.items = eh::legend(*s.data, -1, s.h24);
  const int y = detail_bar::bottom() + s.gap, w = s.glass.w - 2 * s.pad, h = s.keys_y() - s.gap - y;
  s.main = {s.pad, y, w, h};
  if (!wants_panel()) return s;
  if (s.arrangement == eh::PANEL) {
    const int side = std::min(ui::px(420), s.glass.w / 3);
    s.main.w = w - side - s.gap;
    s.panel = {s.pad + s.main.w + s.gap, y, side, h};
  } else {
    const int under = h * 2 / 5;
    s.main.h = h - under - s.gap;
    s.panel = {s.pad, y + s.main.h + s.gap, w, under};
  }
  return s;
}

// ---- The tabs

static const char *tab_word(eh::What w) {
  using namespace screen_text;
  return tr(w == eh::SOLAR     ? txt::energy_solar
            : w == eh::STORAGE ? txt::energy_history_storage
            : w == eh::DEVICES ? txt::energy_history_devices
                               : txt::energy_history_usage);
}

static uint32_t tab_icon(eh::What w) {
  return w == eh::SOLAR     ? 0xF0A72
         : w == eh::STORAGE ? 0xF0080
         : w == eh::DEVICES ? 0xF0241
                            : 0xF02DC;  // home, sun, battery, flash
}

// The tabs as they fit beside the back key: each a word, or its icon with the chosen one's word beside it.
struct TabRow {
  std::vector<eh::What> whats;
  int room = 0, total = 0;
  std::vector<int> widths;
  const lv_font_t *words = nullptr, *glyphs = nullptr;  // no glyphs: words
  bool chosen_word = true;

  // The row with this font and this much room around each; true where it fits.
  bool fits(const lv_font_t *font, int around) {
    words = font;
    total = 0;
    for (size_t i = 0; i < whats.size(); ++i) {
      const bool chosen = whats[i] == ask.what;
      int w = glyphs ? line_h(glyphs) : width_of(tab_word(whats[i]), font);
      if (glyphs && chosen && chosen_word) w += ui::px(6) + width_of(tab_word(whats[i]), font);
      widths[i] = w + 2 * around;
      total += widths[i];
    }
    return total <= room;
  }
  // What is left of the room around each word, half of it on either side.
  int around(const lv_font_t *font) {
    fits(font, 0);
    return (room - total) / (2 * int(whats.size()));
  }
};

// The words with room around each; where they do not fit, less room around them, then the small font (on a glass 320
// wide "Devices" stood past the capsule's end and the glass's); where four do not fit even so, each tab its icon and
// the chosen one its word beside it: less room, then the small font, then the chosen one's icon alone, until they fit.
static TabRow plan_tabs(const Sheet &s, int room) {
  TabRow row;
  // The tabs the house has (Home Assistant's Energy settings, `tb`): no Solar without solar, no Storage without a
  // battery (docs/ENERGY_HISTORY.md, "Tabs").
  row.whats = eh::tabs_of(house_tabs);
  row.widths.resize(row.whats.size());
  row.room = room;
  if (row.fits(s.title, ui::px(16)) || row.fits(s.title, std::max(ui::px(6), row.around(s.title)))) return row;
  if (row.fits(s.small, std::clamp(row.around(s.small), ui::px(4), ui::px(16)))) return row;
  row.glyphs = rt::mini_icon_font ? rt::mini_icon_font : detail_bar::icon_font;
  if (!row.glyphs) return row;
  int around = ui::px(12);
  while (!row.fits(s.title, around) && around > ui::px(4)) --around;
  if (row.total <= room || row.fits(s.small, around)) return row;
  row.chosen_word = false;
  row.fits(s.small, ui::px(10));
  return row;
}

static void tab(const Sheet &s, const TabRow &row, size_t i, const kit::Rect &at) {
  const eh::What what = row.whats[i];
  const bool on = ask.what == what;
  // The chosen tab is a key on the bar's capsule (a card's ground), the others its words.
  auto *key = kit::box(s.root, {at, theme::KEY, at.h / 2});
  lv_obj_set_style_bg_opa(key, on ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
  lv_obj_set_style_bg_opa(key, LV_OPA_COVER, LV_STATE_PRESSED);
  lv_obj_set_style_bg_color(key, theme::color(theme::KEY_PRESSED), LV_STATE_PRESSED);
  kit::gives(key);
  // On a glass of ink the key's grey is no shape: the chosen tab gets the rim a key has there (docs/PAPER.md).
  theme::rim(key, on);
  lv_obj_add_flag(key, LV_OBJ_FLAG_CLICKABLE);
  if (!on) kit::taps(key, tab_key, reinterpret_cast<void *>(uintptr_t(what)));
  tell(std::string("tab-") + eh::WHAT_WORDS[what], key);
  overlay_card::touchable(key, at.h);
  const theme::Role ink = on ? theme::INK : theme::SUBTLE;
  const char *word = tab_word(what);
  if (!row.glyphs) {
    lv_obj_center(kit::words(key, word, {.w = at.w, .font = row.words, .ink = ink, .align = LV_TEXT_ALIGN_CENTER}));
    return;
  }
  const int icon_w = line_h(row.glyphs), lead = ui::px(6);
  const int word_w = on && row.chosen_word ? width_of(word, row.words) : 0;
  const int x = (at.w - icon_w - (word_w ? lead + word_w : 0)) / 2;
  kit::words(
      key, tile_icon::utf8(tab_icon(what)),
      {.x = x, .y = (at.h - icon_w) / 2, .w = icon_w, .font = row.glyphs, .ink = ink, .align = LV_TEXT_ALIGN_CENTER});
  if (word_w)
    kit::words(
        key, word,
        {.x = x + icon_w + lead, .y = (at.h - line_h(row.words)) / 2, .w = word_w, .font = row.words, .ink = ink});
}

static void tab_row(const Sheet &s) {
  const auto bar = detail_bar::metrics();
  const int h = std::min(bar.key, line_h(s.title) + ui::px(20)), y = bar.y + (bar.key - h) / 2;
  // The room beside the back key, to as far from the capsule's right end as the back key stands from its left.
  const int left = bar.x + bar.key + bar.gap, room = s.glass.w - bar.x - left;
  const TabRow row = plan_tabs(s, room);
  // In the middle of the glass where the tabs fit there, else in the room beside the back key.
  int x = s.glass.w / 2 - row.total / 2;
  if (x < left) x = left + std::max(0, (room - row.total) / 2);
  for (size_t i = 0; i < row.whats.size(); ++i) {
    tab(s, row, i, {x, y, row.widths[i], h});
    x += row.widths[i];
  }
}

// ---- The keys at the bottom, within a hand's reach

// The four spans: the word in the key's font where four fit, else in the small font, else its first letter.
static void span_keys(const Sheet &s, const kit::Rect &at) {
  theme::rim(kit::box(s.root, {at, theme::CARD, at.h / 2}), true);
  std::string words[] = {
      screen_text::tr(screen_text::txt::energy_history_day), screen_text::tr(screen_text::txt::energy_history_week),
      screen_text::tr(screen_text::txt::energy_history_month), screen_text::tr(screen_text::txt::energy_history_year)};
  const int inset = std::max(3, at.h / 12), w = (at.w - 2 * inset) / 4, h = at.h - 2 * inset;
  const auto widest = [&](const lv_font_t *font) {
    int most = 0;
    for (const auto &word : words) most = std::max(most, width_of(word, font));
    return most;
  };
  const lv_font_t *font = widest(s.words) + ui::px(10) <= w ? s.words : s.small;
  if (font == s.small && widest(s.small) + ui::px(2) > w) {
    font = s.words;
    for (auto &word : words) word = word.substr(0, (static_cast<unsigned char>(word[0]) & 0x80) ? 2 : 1);
  }
  for (int i = 0; i < 4; ++i) {
    const bool on = int(ask.span) == i;
    const int own_w = i == 3 ? at.w - 2 * inset - 3 * w : w;
    auto *key = kit::box(s.root, {{at.x + inset + i * w, at.y + inset, own_w, h}, theme::ACCENT, h / 2});
    lv_obj_set_style_bg_opa(key, on ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_opa(key, LV_OPA_COVER, LV_STATE_PRESSED);
    kit::gives(key);
    lv_obj_add_flag(key, LV_OBJ_FLAG_CLICKABLE);
    if (!on) {
      lv_obj_set_style_bg_color(key, theme::color(theme::ACCENT_TINT), LV_STATE_PRESSED);
      kit::taps(key, span_key, reinterpret_cast<void *>(uintptr_t(i)));
    }
    tell(std::string("span-") + eh::SPAN_WORDS[i], key);
    // The key's width as it was asked for: LVGL lays the key out only after this, so it would read 0 here.
    lv_obj_center(kit::words(
        key, words[i],
        {.w = own_w, .font = font, .ink = on ? theme::ON_ACCENT : theme::INK, .align = LV_TEXT_ALIGN_CENTER}));
    overlay_card::touchable(key, h);
  }
}

// The period before, the four spans, the period after.
static void period_keys(const Sheet &s) {
  const auto reach = overlay_card::reach(s.glass.w, s.glass.w - 2 * s.pad);
  const int y = s.keys_y(), key = s.key;
  tell("earlier",
       step_to(s.root, {reach.x, y, key, key}, CHEVRON_LEFT, ask.back < eh::max_back(ask.span), step_key, 0));
  tell("later", step_to(s.root, {reach.x + reach.w - key, y, key, key}, CHEVRON_RIGHT, ask.back > 0, step_key, 1));
  span_keys(s, {reach.x + key + s.gap, y, reach.w - 2 * (key + s.gap), key});
}

// ---- The number and what it is made of

// The words over the number, `room` wide: the first that fits of the period with when the batteries are full (or
// empty), with what they do, and the period alone.
static std::string label_words(const Sheet &s, int room) {
  if (!s.data) return s.period();
  std::vector<std::string> choices;
  const std::string until = eh::storage_until(*s.data, s.h24);
  if (!until.empty()) choices.push_back(eh::period_label(*s.data) + " \u00B7 " + until);
  choices.push_back(s.period());
  for (const auto &words : choices)
    if (width_of(words, s.words) + 2 <= room) return words;
  return eh::period_label(*s.data);
}

// The number under its words. Its unit moves along when a finger changes the number (place_unit).
static void number_row(const Sheet &s, int room) {
  const int x = s.main.x, y = s.main.y, word_h = line_h(s.words), big_h = line_h(s.big);
  const std::string number = s.number();
  shown.label_words = label_words(s, room);
  shown.label = kit::words(s.root, shown.label_words,
                           {.x = x, .y = y, .w = std::max(1, room), .font = s.words, .ink = theme::MUTED});
  shown.number = kit::words(s.root, number, {.x = x, .y = y + word_h, .w = width_of(number, s.big) + 2, .font = s.big});
  lv_label_set_long_mode(shown.number, LV_LABEL_LONG_CLIP);
  lv_obj_set_width(shown.number, LV_SIZE_CONTENT);
  // Roboto's digits stand on the baseline a fifth of the line above the foot of the line: the unit stands there too. As
  // wide as its widest form: a finger on Storage changes "%" to "kWh" and back.
  shown.unit = kit::words(s.root, s.unit(),
                          {.x = x,
                           .y = y + word_h + big_h - word_h - (big_h - word_h) / 5,
                           .w = std::max(width_of(s.unit(), s.words), width_of("kWh", s.words)) + 2,
                           .font = s.words,
                           .ink = theme::MUTED});
  place_unit();
}

// The legend: a line for each thing the period is made of.
struct LegendAt {
  int x = 0, y = 0, w = 0;
  const lv_font_t *font = nullptr;
  int columns = 1;       // filled row by row
  bool right = false;    // its lines end at the right
  bool stacked = false;  // the name over its value, else both on one line
};

static int legend_dot() { return std::max(6, ui::px(10)); }
static int legend_column_gap() { return ui::px(16); }

static int legend_width(const eh::Legend &item, const lv_font_t *font, bool unit = true) {
  const int dot = item.layer != -1 ? 2 * legend_dot() : 0;
  return dot + width_of(item.name + " " + (unit ? item.value : bare(item.value)), font) + 2;
}

static int widest_legend(const Sheet &s, int at_least) {
  for (const auto &item : s.items) at_least = std::max(at_least, legend_width(item, s.words));
  return at_least;
}

static lv_color_t legend_color(const Sheet &s, const eh::Legend &item) {
  if (item.layer >= 0 && s.data && item.layer < int(s.data->layers.size())) return paint(s.data->layers[item.layer]);
  return theme::color(item.layer == -3 ? theme::ENERGY_REST : theme::SLATE);
}

// One line: a dot in the layer's colour, its name and its value.
static void legend_line(const Sheet &s, const eh::Legend &item, const LegendAt &at, const kit::Rect &room) {
  const int dot = legend_dot(), lead = item.layer != -1 ? dot * 2 : 0;
  const std::string value = shown.bare_legend ? bare(item.value) : item.value;
  const std::string words = at.stacked ? item.name : item.name + " " + value;
  const int w = width_of(words, at.font) + 2;
  const int x = at.right ? room.x + room.w - std::min(lead + w, room.w) : room.x;
  if (lead) {
    auto *mark = kit::box(s.root, {{x, room.y + (room.h - dot) / 2, dot, dot}, theme::CARD, LV_RADIUS_CIRCLE});
    lv_obj_set_style_bg_color(mark, legend_color(s, item), 0);
    // A light tone on paper (the sun's) would vanish on the page: a ring keeps the dot a shape.
    theme::rim(mark, true);
  }
  // The words take the column less the dot, so a long line ends in dots before the graph, never under it. At the left a
  // finger's value, longer than the period's, may take the rest of the column.
  const int most = std::max(1, room.w - lead);
  auto *line = kit::words(s.root, words,
                          {.x = x + lead,
                           .y = room.y,
                           .w = at.right || at.stacked ? std::min(w, most) : most,
                           .font = at.font,
                           .ink = theme::MUTED});
  shown.legend_values.push_back(
      at.stacked ? kit::words(s.root, value, {.x = x + lead, .y = room.y + room.h, .w = room.w - lead, .font = s.words})
                 : line);
}

// Returns the height it takes. Where a line does not fit its column with its unit, every value gives it up.
static int legend(const Sheet &s, const LegendAt &at) {
  const int column_gap = legend_column_gap(), column_w = (at.w - (at.columns - 1) * column_gap) / at.columns;
  const int line = line_h(at.font), step = at.stacked ? line + line_h(s.words) + ui::px(6) : line + ui::px(2);
  shown.bare_legend = false;
  for (const auto &item : s.items)
    if (!at.stacked && legend_width(item, at.font) > column_w) shown.bare_legend = true;
  const int count = int(s.items.size());
  for (int i = 0; i < count; ++i)
    legend_line(s, s.items[i], at,
                {at.x + i % at.columns * (column_w + column_gap), at.y + i / at.columns * step, column_w, line});
  return (count + at.columns - 1) / at.columns * step;
}

// The number and its legend: beside the graph on wide, low glass; above it otherwise, the legend at the right while its
// lines fit beside the number (into half the gap above it) or, on narrow glass and for four layers (the sun, the
// battery, the grid and a home meter's own), under it. Returns the room that is left for the graph.
static kit::Rect headline(const Sheet &s) {
  const kit::Rect &main = s.main;
  const int word_h = line_h(s.words), number_h = word_h + line_h(s.big), count = int(s.items.size());
  const auto under = [&](int used) {
    return kit::Rect{main.x, main.y + number_h + used, main.w, main.h - number_h - used};
  };
  // A big glass's panel says what the period is made of, with each source's share: there it is the legend, and the
  // number stands alone (the same sources beside it and in the panel were said twice).
  shown.panel_legend = s.panel.w > 0 && s.data && !s.data->totals.empty();
  shown.stacked_legend = false;
  if (shown.panel_legend) {
    number_row(s, main.w);
    return under(ui::px(8));
  }
  if (s.arrangement == eh::SIDE) {
    int widest = width_of(s.number(), s.big) + width_of(s.unit(), s.words) + ui::px(30);
    for (const auto &item : s.items)
      widest = std::max(widest, width_of(item.name + " " + item.value, s.small) + ui::px(26));
    const int lead = std::min(main.w * 2 / 5, std::max(ui::px(180), widest));
    number_row(s, lead);
    // Each name over its value where the column is tall enough, else one line each in the small font (a 480 x 320 glass
    // holds two layers so, not three).
    const int top = main.y + number_h + ui::px(18), stacked_h = count * (line_h(s.small) + word_h + ui::px(6));
    shown.stacked_legend = top + stacked_h <= main.y + main.h;
    legend(s, {.x = main.x,
               .y = shown.stacked_legend ? top : top - ui::px(8),
               .w = lead,
               .font = s.small,
               .stacked = shown.stacked_legend});
    return {main.x + lead + s.gap, main.y, main.w - lead - s.gap, main.h};
  }
  const int lines_h = count * (word_h + ui::px(2));
  if (s.arrangement == eh::TALL || lines_h > number_h + s.gap / 2) {
    // As many columns as its widest line allows, the rows as even as they go: four layers stand two by two, so the
    // graph keeps its height.
    const int column_gap = legend_column_gap(), most = std::max(1, count);
    int columns = std::clamp((main.w + column_gap) / (widest_legend(s, 1) + column_gap), 1, most);
    const int rows = (most + columns - 1) / columns;
    columns = (most + rows - 1) / rows;
    number_row(s, main.w);
    const int used =
        legend(s, {.x = main.x, .y = main.y + number_h + ui::px(10), .w = main.w, .font = s.words, .columns = columns});
    return under(ui::px(10) + used + ui::px(8));
  }
  // At the right: the words over the number keep clear of its widest line.
  number_row(s, main.w - widest_legend(s, 0) - ui::px(12));
  legend(s, {.x = main.x, .y = main.y + number_h - lines_h, .w = main.w, .font = s.words, .right = true});
  return under(ui::px(8));
}

// ---- The graph's card

static void say(const Sheet &s, const kit::Rect &card, uint16_t id) {
  kit::words(s.root, screen_text::tr(id),
             {.x = card.x,
              .y = card.y + (card.h - line_h(s.words)) / 2,
              .w = card.w,
              .font = s.words,
              .ink = theme::SUBTLE,
              .align = LV_TEXT_ALIGN_CENTER});
}

// The keys to the pages of devices, at the ends of a rail, and the page between them. On a card too short for two keys
// of a finger's size and the page (480 x 320), the keys are drawn smaller and still take a finger's size of taps
// (touchable).
static void page_rail(const Sheet &s, const kit::Rect &rail) {
  const int line = line_h(s.small);
  const int drawn = std::max(ui::px(24), std::min(rail.w, (rail.h - line - ui::px(4)) / 2));
  const int x = rail.x + (rail.w - drawn) / 2;
  tell("page-up", step_to(s.root, {x, rail.y, drawn, drawn}, CHEVRON_UP, s.data->page > 0, page_key, 0));
  tell("page-down", step_to(s.root, {x, rail.y + rail.h - drawn, drawn, drawn}, CHEVRON_DOWN,
                            s.data->page + 1 < s.data->pages, page_key, 1));
  kit::words(s.root, std::to_string(s.data->page + 1) + "/" + std::to_string(s.data->pages),
             {.x = rail.x - ui::px(8),
              .y = rail.y + rail.h / 2 - line / 2,
              .w = rail.w + ui::px(16),
              .font = s.small,
              .ink = theme::MUTED,
              .align = LV_TEXT_ALIGN_CENTER});
}

// As many rows as the card holds at a finger's height each; the question changes when that is not what it asked.
static void device_list(const Sheet &s, const kit::Rect &card, const kit::Rect &inside) {
  const int row_h = std::max(ui::touch_min(), line_h(s.title) + ui::px(20));
  const int per = std::clamp(inside.h / row_h, 2, int(eh::MAX_ROWS));
  const bool paged = s.data->pages > 1;
  if (per != ask.per && ask.page == 0 && (paged || s.data->rows.size() >= ask.per)) {
    ask.per = uint8_t(per);
    request();
  }
  if (s.data->rows.empty()) say(s, card, screen_text::txt::energy_history_empty);
  rows(s.root, *s.data, inside.x, inside.y, inside.w - (paged ? s.key + s.gap : 0), inside.h, per);
  if (paged) page_rail(s, {inside.x + inside.w - s.key, inside.y, s.key, inside.h});
}

static void axis_word(const Sheet &s, const std::string &words, const kit::Rect &at, lv_text_align_t align) {
  kit::words(s.root, words, {.x = at.x, .y = at.y, .w = at.w, .font = s.small, .ink = theme::SUBTLE, .align = align});
}

// The hours, days or months under the bars, as many as fit.
static void axis_under(const Sheet &s, int left, int y) {
  const float slot = float(shown.plot_w) / s.data->n;
  int widest = 0;
  for (const auto &l : eh::axis(*s.data, s.h24, [](int) { return true; }))
    widest = std::max(widest, width_of(l.second, s.small));
  const auto fits = [&](int n) { return n * (widest + ui::px(10)) <= shown.plot_w; };
  for (const auto &l : eh::axis(*s.data, s.h24, fits)) {
    const int middle = left + int(slot * (l.first + 0.5f)), w = width_of(l.second, s.small) + 2;
    axis_word(s, l.second, {middle - w / 2, y, w, 0}, LV_TEXT_ALIGN_CENTER);
  }
}

// A line across at a round value with its number in the margin, the bars, the words under them.
static void graph(const Sheet &s, const kit::Rect &inside) {
  shown.scale = eh::scale(*s.data);
  const std::string line_text = eh::kwh(shown.scale.line, true);
  const int line = line_h(s.small), margin = ui::px(6);
  const int gutter = width_of(line_text, s.small) + ui::px(10), plot_h = inside.h - line - margin;
  shown.chart = kit::box(s.root, {{inside.x, inside.y, inside.w, plot_h}, theme::CARD});
  lv_obj_set_style_bg_opa(shown.chart, LV_OPA_TRANSP, 0);
  lv_obj_add_flag(shown.chart, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(shown.chart, draw, LV_EVENT_DRAW_MAIN, nullptr);
  for (const auto event : {LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST})
    lv_obj_add_event_cb(shown.chart, touch, event, nullptr);
  tell("chart", shown.chart);
  // Storage: the base stands where the room above and below it share the plot as out and in share their kWh, and the
  // charge's scale takes a narrow margin at the right ("100%" at the top).
  const std::string full = std::string("100") + screen_text::percent_sign();
  const int charge_margin = s.data->charge.empty() ? 0 : width_of(full, s.small) + margin;
  const float span = shown.scale.top + shown.scale.bottom;
  shown.plot_x = gutter;
  shown.plot_w = inside.w - gutter - charge_margin;
  shown.plot_h = plot_h - 1;
  shown.zero = span > 0 ? int(std::lround(shown.plot_h * shown.scale.top / span)) : shown.plot_h;
  const float per_kwh = float(shown.zero) / shown.scale.top;
  const int base = inside.y + shown.zero, left = inside.x + gutter;
  if (shown.scale.line > 0)
    axis_word(s, line_text,
              {inside.x, base - int(std::lround(shown.scale.line * per_kwh)) - line / 2, gutter - margin, 0},
              LV_TEXT_ALIGN_RIGHT);
  if (shown.scale.line_below > 0) {
    const int y = base + int(std::lround(shown.scale.line_below * per_kwh));
    if (y + line / 2 < inside.y + shown.plot_h)
      axis_word(s, eh::kwh(shown.scale.line_below, true), {inside.x, y - line / 2, gutter - margin, 0},
                LV_TEXT_ALIGN_RIGHT);
  }
  if (charge_margin)
    axis_word(s, full, {left + shown.plot_w + margin, inside.y - line / 2 + 1, charge_margin - margin, 0},
              LV_TEXT_ALIGN_LEFT);
  axis_under(s, left, inside.y + inside.h - line);
}

static bool has_values(const eh::Data &d) {
  const auto known = [](float v) { return std::isfinite(v); };
  const auto any = [&](const std::vector<float> &values) { return std::any_of(values.begin(), values.end(), known); };
  return d.n > 0 && std::any_of(d.series.begin(), d.series.end(), any);
}

static void graph_card(const Sheet &s, const kit::Rect &card) {
  auto *ground = kit::box(s.root, {{card.x, card.y, card.w, card.h}, theme::CARD, ui::px(22)});
  theme::rim(ground, true);
  lv_obj_set_style_border_width(ground, 1, 0);
  lv_obj_set_style_border_color(ground, theme::color(theme::LINE), 0);
  const int pad = ui::px(12);
  const kit::Rect inside{card.x + pad, card.y + pad, card.w - 2 * pad, card.h - 2 * pad};
  if (!s.data) say(s, card, screen_text::txt::history_loading);
  else if (s.data->error) say(s, card, screen_text::txt::energy_history_empty);
  else if (ask.what == eh::DEVICES) device_list(s, card, inside);
  else if (!has_values(*s.data)) say(s, card, screen_text::txt::energy_history_empty);
  else graph(s, inside);
}

// ---- A big glass's panel: where the period's energy came from (or where the sun's went), and the devices that used it

// A bar of the sources, and each with its share. Returns where the next part starts.
static int sources(const Sheet &s, const kit::Rect &in) {
  int y = in.y;
  kit::words(
      s.root,
      screen_text::tr(ask.what == eh::SOLAR ? screen_text::txt::energy_solar : screen_text::txt::energy_history_usage),
      {.x = in.x, .y = y, .w = in.w, .font = s.title});
  y += line_h(s.title) + ui::px(10);
  const auto &totals = s.data->totals;
  float sum = 0;
  for (float t : totals) sum += std::max(0.0f, t);
  const int bar_h = ui::px(12);
  int x = in.x;
  for (size_t l = 0; l < totals.size(); ++l) {
    const int w = sum > 0 ? int(in.w * std::max(0.0f, totals[l]) / sum) : 0;
    if (w > 2) {
      auto *part = kit::box(s.root, {{x, y, w - 2, bar_h}, theme::CARD, bar_h / 2});
      lv_obj_set_style_bg_color(part, paint(s.data->layers[l]), 0);
    }
    x += w;
  }
  y += bar_h + ui::px(10);
  const int half = in.w / 2;
  for (const auto &item : s.items) {
    kit::words(s.root, item.name, {.x = in.x, .y = y, .w = half, .font = s.words, .ink = theme::MUTED});
    auto *share = kit::words(s.root, share_line(*s.data, item, -1),
                             {.x = in.x + half, .y = y, .w = half, .font = s.words, .align = LV_TEXT_ALIGN_RIGHT});
    if (shown.panel_legend) shown.legend_values.push_back(share);
    y += line_h(s.words) + ui::px(4);
  }
  return y + ui::px(14);
}

static void panel_devices(const Sheet &s, const kit::Rect &in) {
  kit::words(s.root, screen_text::tr(screen_text::txt::energy_history_devices),
             {.x = in.x, .y = in.y, .w = in.w, .font = s.title});
  const int y = in.y + line_h(s.title) + ui::px(8), row_h = std::max(ui::touch_min(), line_h(s.title) + ui::px(24));
  const int count = std::clamp((in.y + in.h - y) / row_h, 0, int(eh::MAX_ROWS));
  if (count <= 0) return;
  shown.panel = answer_to(panel_ask);
  if (shown.panel) rows(s.root, *shown.panel, in.x, y, in.w, count * row_h, count);
  if (panel_ask.per != count) {
    panel_ask.per = uint8_t(count);
    send(panel_ask);
  }
}

static void side_panel(const Sheet &s) {
  const kit::Rect &at = s.panel;
  theme::rim(kit::box(s.root, {.at = at, .ground = theme::CARD, .radius = ui::px(22), .line = theme::LINE}), true);
  if (ask.what == eh::STORAGE) {
    if (s.data) storage_panel(s.root, *s.data, at.x, at.y, at.w, at.h, s.title, s.words, s.big);
    return;
  }
  const int pad = ui::px(18), bottom = at.y + at.h - pad;
  kit::Rect in{at.x + pad, at.y + pad, at.w - 2 * pad, at.h - 2 * pad};
  if (s.data && !s.data->totals.empty()) in.y = sources(s, in);
  in.h = bottom - in.y;
  panel_devices(s, in);
}

void open(lv_obj_t *root) {
  shown = Open{};
  shown.root = root;
  // Its tile is the card's own entity and never changes: what changes is the app's answer, which builds it again.
  rt::card_shaped(rt::detail_sensor, rt::entity_shape);
  overlay_card::frame(root, overlay_card::graph);
  panel_ask.what = eh::DEVICES;
  panel_ask.span = ask.span;
  panel_ask.back = ask.back;
  panel_ask.id.clear();
  panel_ask.page = 0;
  shown.data = answer_to(ask);
  // The top bar: the back key, and the tabs or the name of the device or the group.
  const bool tabs = ask.what != eh::DEVICE && !(ask.what == eh::DEVICES && !ask.id.empty());
  const std::string name = shown.data && !shown.data->name.empty() ? shown.data->name : title_name;
  tell("back", detail_bar::make(root, tabs ? "" : name, {detail_bar::BACK, back_key}).back);
  const Sheet s = plan_sheet(root);
  if (tabs) tab_row(s);
  period_keys(s);
  graph_card(s, headline(s));
  if (s.panel.w > 0) side_panel(s);
  if (anything_to_ask() && esphome::millis() - asked_at > 3000) request();
  else if (!again) watch();
  tell_layout(root);
}

// ---- Used today and Solar today: a tile with the day's number and today's hours
//
// The hours are one object that paints in its draw event: a past hour its layers from the bottom up, an hour to come a
// stub of the empty history's grey (or the sun's forecast, lighter), so the day reads as a day from its first hour.
static std::unordered_map<lv_obj_t *, std::shared_ptr<const eh::Data>> today_of;

static void today_draw(lv_event_t *e) {
  auto *obj = static_cast<lv_obj_t *>(lv_event_get_current_target(e));
  rt::CardScope look(obj);  // a tile of the grid: in its card's look (docs/THEME.md "A card's look")
  auto found = today_of.find(obj);
  if (found == today_of.end() || !found->second) return;
  const eh::Data &d = *found->second;
  auto *layer = lv_event_get_layer(e);
  lv_area_t a;
  lv_obj_get_coords(obj, &a);
  const int w = lv_area_get_width(&a), h = lv_area_get_height(&a), n = std::max<int>(d.n, 24);
  if (w <= 0 || h <= 2) return;
  float top = 0.01f;
  for (int i = 0; i < n; ++i) {
    const float b = i < d.n ? d.bucket(i) : NAN;
    if (std::isfinite(b)) top = std::max(top, b);
    if (i < int(d.forecast.size()) && std::isfinite(d.forecast[i])) top = std::max(top, d.forecast[i]);
  }
  top *= 1.05f;
  const float slot = float(w) / n;
  const int bar_w = std::max(1, int(slot * 0.62f)), radius = std::min(bar_w / 3, ui::px(2)), base = a.y2,
            stub = std::max(2, ui::px(4));
  for (int i = 0; i < n; ++i) {
    const int x1 = a.x1 + int(slot * i + (slot - bar_w) / 2), x2 = x1 + bar_w - 1;
    const float b = i < d.n ? d.bucket(i) : NAN;
    const float f = i < int(d.forecast.size()) && std::isfinite(d.forecast[i]) ? d.forecast[i] : 0.0f;
    if (!std::isfinite(b) && f <= 0) {
      fill_rect(layer, x1, base - stub + 1, x2, base, theme::color(theme::HISTORY_EMPTY), LV_OPA_COVER, 0);
      continue;
    }
    float sum = 0;
    int y = base + 1;
    for (size_t l = 0; l < d.series.size(); ++l) {
      if (i >= int(d.series[l].size()) || !std::isfinite(d.series[l][i]) || d.series[l][i] <= 0) continue;
      sum += d.series[l][i];
      const int to = base + 1 - int(std::lround(sum / top * h));
      if (to >= y) continue;
      fill_rect(layer, x1, to, x2, y - 1, paint(d.layers[l]), LV_OPA_COVER, 0);
      y = to;
    }
    if (f > sum) {
      const int to = base + 1 - int(std::lround(f / top * h));
      if (to < y) fill_rect(layer, x1, to, x2, y - 1, theme::color(theme::ENERGY_SOLAR), LV_OPA_30, radius);
    }
  }
}

void render_tile(rt::Widgets &w, const rt::Tile &t, int width, int height) {
  rt::begin_extra(w, rt::Drawn::ENERGY_TODAY, width, height);
  auto *&bars = w.parts[0], *&name = w.parts[1], *&number = w.parts[2], *&unit = w.parts[3];
  auto label = [&](lv_obj_t *&o) {
    if (o) return;
    o = kit::words(w.extra, "", {});
  };
  if (!bars) {
    bars = kit::canvas(w.extra, today_draw);
    lv_obj_add_event_cb(
        bars, [](lv_event_t *e) { today_of.erase(static_cast<lv_obj_t *>(lv_event_get_current_target(e))); },
        LV_EVENT_DELETE, nullptr);
  }
  label(name);
  label(number);
  label(unit);
  const auto &data = t.extra().today;
  const lv_font_t *name_font = w.title_font ? w.title_font : rt::label_font ? rt::label_font : rt::detail_font;
  const lv_font_t *unit_font = rt::small_font ? rt::small_font : rt::detail_font;
  const int name_h = line_h(name_font), unit_w = width_of("kWh", unit_font) + 2, gap = ui::px(8);
  const std::string value = data ? eh::kwh(data->used, false) : "--";
  // The day's number in the value font where it fits the card's room, else the tile's own value font.
  const bool wide = width * 2 >= height * 3;
  const lv_font_t *big = rt::watch_value_font ? rt::watch_value_font : w.value_font;
  const int text_w = wide ? std::max(width * 2 / 5, width_of(value, big) + unit_w + ui::px(10)) : width;
  if (!big || width_of(value, big) + unit_w + ui::px(8) > text_w || name_h + line_h(big) > height) big = w.value_font;
  const int big_h = line_h(big);
  for (auto *o : {name, number, unit}) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
  lv_obj_set_style_text_font(name, name_font, 0);
  lv_obj_set_style_text_color(name, theme::color(theme::INK), 0);
  lv_label_set_text(name, t.name.c_str());
  kit::place(name, {0, 0, std::max(1, text_w), name_h});
  lv_obj_set_style_text_font(number, big, 0);
  lv_obj_set_style_text_color(number, theme::color(theme::INK), 0);
  lv_label_set_text(number, value.c_str());
  const int number_w = std::min(width_of(value, big) + 2, std::max(1, text_w - unit_w - ui::px(6)));
  const int number_y = wide ? height - big_h : name_h;
  kit::place(number, {0, number_y, number_w, big_h});
  lv_obj_set_style_text_font(unit, unit_font, 0);
  lv_obj_set_style_text_color(unit, theme::color(theme::MUTED), 0);
  lv_label_set_text(unit, "kWh");
  kit::place(unit, {number_w + ui::px(6), number_y + big_h - line_h(unit_font) - big_h / 8, unit_w, line_h(unit_font)});
  // The hours: beside the words on a wide card, under them on any other, wherever a few pixels are left.
  int bx = 0, by = 0, bw = width, bh = 0;
  if (wide) {
    bx = text_w + gap;
    by = height / 4;
    bw = width - bx;
    bh = height - by;
  } else {
    by = name_h + big_h + gap;
    bh = height - by;
  }
  const bool shows = bw > ui::px(40) && bh > ui::px(10);
  if (shows) {
    lv_obj_remove_flag(bars, LV_OBJ_FLAG_HIDDEN);
    kit::place(bars, {bx, by, bw, bh});
    today_of[bars] = data;
    lv_obj_invalidate(bars);
  } else {
    lv_obj_add_flag(bars, LV_OBJ_FLAG_HIDDEN);
  }
}

}  // namespace energy_history_view
#endif  // SD_MOD_ENERGY_HISTORY
