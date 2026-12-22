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

// ---- What the card asks, and what it was told
static eh::Ask ask;
static eh::Ask panel_ask;                // the devices beside a big glass's graph
static std::vector<std::string> groups;  // the groups opened on the way here, for the back key
static bool device_from_list = false;    // a device opened from the list goes back to it
static eh::Ask list_ask;                 // ... the list it came from
static std::string title_name;           // the device's or the group's name while its answer is on its way
static std::vector<std::shared_ptr<const eh::Data>> kept;  // the last answers, newest last
static uint8_t house_tabs = eh::TABS_ALL;                  // the tabs the house has, from the last answer (`tb`)
constexpr size_t KEPT = 6;
static uint32_t asked_at = 0;
static lv_timer_t *again = nullptr;  // asks once more when no answer came

// ---- What a finger changes while the card is open
struct Open {
  lv_obj_t *root = nullptr, *chart = nullptr, *label = nullptr, *number = nullptr, *unit = nullptr,
           *legend_root = nullptr;
  std::vector<lv_obj_t *> legend_values;
  std::shared_ptr<const eh::Data> data, panel;  // held while the card shows them: a row's tap reads its device
  eh::Scale scale;
  int finger = -1;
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

static std::shared_ptr<const eh::Data> answer_to(const eh::Ask &a) {
  for (auto it = kept.rbegin(); it != kept.rend(); ++it)
    if (a.answered_by(**it)) return *it;
  return nullptr;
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
static void ask_again(lv_timer_t *);
// Asks for what the card stands on (and the devices of its panel) unless an answer is kept; once more after a while.
static void request() {
  if (!answer_to(ask)) send(ask);
  if (wants_devices() && !answer_to(panel_ask)) send(panel_ask);
  asked_at = esphome::millis();
  if (!again) again = lv_timer_create(ask_again, 10000, nullptr);
  else lv_timer_reset(again);
}

static void ask_again(lv_timer_t *) {
  if (!visible()) {
    lv_timer_delete(again);
    again = nullptr;
    return;
  }
  if (!answer_to(ask) || (wants_devices() && !answer_to(panel_ask))) request();
  else {
    lv_timer_delete(again);
    again = nullptr;
  }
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
  for (auto it = kept.begin(); it != kept.end();)
    if ((*it)->what == data->what && (*it)->span == data->span && (*it)->back == data->back && (*it)->id == data->id &&
        (*it)->page == data->page)
      it = kept.erase(it);
    else ++it;
  kept.push_back(data);
  if (kept.size() > KEPT) kept.erase(kept.begin());
  // Drawn when it is what the card shows; an answer to an earlier question waits in `kept`.
  if (visible() && (ask.answered_by(*data) || (wants_devices() && panel_ask.answered_by(*data)))) rebuild();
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
static void draw(lv_event_t *e) {
  auto *obj = static_cast<lv_obj_t *>(lv_event_get_current_target(e));
  if (!shown.data || obj != shown.chart) return;
  const eh::Data &d = *shown.data;
  auto *layer = lv_event_get_layer(e);
  lv_area_t a;
  lv_obj_get_coords(obj, &a);
  const int left = a.x1 + shown.plot_x, base = a.y1 + shown.zero, w = shown.plot_w, h = shown.plot_h;
  if (d.n == 0 || w <= 0 || h <= 0 || shown.zero <= 0) return;
  const float top = shown.scale.top, per_kwh = float(shown.zero) / top;
  // The lines across at a round value above the base and below it, and the base.
  if (shown.scale.line > 0) {
    const int line_y = base - int(std::lround(shown.scale.line * per_kwh));
    fill_rect(layer, left, line_y, left + w - 1, line_y, theme::color(theme::GRID), LV_OPA_COVER, 0);
  }
  if (shown.scale.line_below > 0) {
    const int below_y = base + int(std::lround(shown.scale.line_below * per_kwh));
    if (below_y < a.y1 + h)
      fill_rect(layer, left, below_y, left + w - 1, below_y, theme::color(theme::GRID), LV_OPA_COVER, 0);
  }
  fill_rect(layer, left, base, left + w - 1, base, theme::color(theme::LINE), LV_OPA_COVER, 0);
  const float slot = float(w) / d.n;
  const float share = d.span == eh::WEEK ? 0.46f : d.span == eh::MONTH ? 0.58f : 0.62f;
  const int bar_w = std::max(2, int(slot * share));
  const int radius = std::min(std::max(1, bar_w / 4), ui::px(4));
  for (int i = 0; i < d.n; ++i) {
    const int x1 = left + int(slot * i + (slot - bar_w) / 2), x2 = x1 + bar_w - 1;
    const lv_opa_t opa = shown.finger < 0 || shown.finger == i ? LV_OPA_COVER : LV_OPA_30;
    float sum = 0;
    int y = base;
    // The layers from the base up; the top one rounded at its top only.
    int last = -1;
    for (size_t l = 0; l < d.series.size(); ++l)
      if (!d.below(l) && i < int(d.series[l].size()) && std::isfinite(d.series[l][i]) && d.series[l][i] > 0)
        last = int(l);
    for (size_t l = 0; l < d.series.size(); ++l) {
      if (d.below(l) || i >= int(d.series[l].size()) || !std::isfinite(d.series[l][i]) || d.series[l][i] <= 0) continue;
      sum += d.series[l][i];
      const int to = base - int(std::lround(sum * per_kwh));
      if (to >= y) continue;
      const lv_color_t c = paint(d.layers[l]);
      if (int(l) == last && y - to > radius) {
        fill_rect(layer, x1, to, x2, y - 1, c, opa, radius);
        fill_rect(layer, x1, y - radius, x2, y - 1, c, opa, 0);
      } else {
        fill_rect(layer, x1, to, x2, y - 1, c, opa, 0);
      }
      y = to;
    }
    // What went in, from the base down; rounded at its foot.
    float depth = 0;
    int yb = base + 1;
    for (size_t l = 0; l < d.series.size(); ++l) {
      if (!d.below(l) || i >= int(d.series[l].size()) || !std::isfinite(d.series[l][i]) || d.series[l][i] <= 0)
        continue;
      depth += d.series[l][i];
      const int to = base + int(std::lround(depth * per_kwh));
      if (to <= yb) continue;
      const lv_color_t c = paint(d.layers[l]);
      if (to - yb > radius) {
        fill_rect(layer, x1, yb, x2, to, c, opa, radius);
        fill_rect(layer, x1, yb, x2, yb + radius, c, opa, 0);
      } else {
        fill_rect(layer, x1, yb, x2, to, c, opa, 0);
      }
      yb = to + 1;
    }
    // What the sun is expected to make in the hours still to come, behind and above what it made.
    if (i < int(d.forecast.size()) && std::isfinite(d.forecast[i]) && d.forecast[i] > sum) {
      const int to = base - int(std::lround(d.forecast[i] * per_kwh));
      if (to < y)
        fill_rect(layer, x1, to, x2, y - 1, theme::color(theme::ENERGY_SOLAR), lv_opa_t(opa * 70 / 255),
                  y - to > radius ? radius : 0);
    }
  }
  // The charge: a line through each bucket's mean, on a ground of the card so it reads over the bars, a ring at the
  // bucket under the finger (or now), and today a dotted line from now to full (or empty) at the power of now.
  if (!d.charge.empty()) {
    auto px_of = [&](int i) { return float(left) + slot * (i + 0.5f); };
    auto py_of = [&](float soc) { return float(a.y1) + (1.0f - std::clamp(soc, 0.0f, 100.0f) / 100.0f) * h; };
    const int width = std::max(2, (ui::px(5) + 1) / 2), halo = width + std::max(2, ui::px(4));
    int mark = shown.finger;
    float mark_soc = mark >= 0 ? d.charge_at(mark) : NAN;
    if (mark < 0 && eh::today(d) && std::isfinite(d.soc_now)) {
      mark = d.now;
      mark_soc = d.soc_now;
    }
    // Every piece of the line, from mean to mean and today from the last mean to now's charge: all their grounds first
    // and then the line, so no ground covers the end of the piece before it where two meet.
    struct Piece {
      float x1, y1, x2, y2;
    };
    std::vector<Piece> pieces;
    for (int i = 0; i + 1 < d.n && i + 1 < int(d.charge.size()); ++i)
      if (std::isfinite(d.charge[i]) && std::isfinite(d.charge[i + 1]))
        pieces.push_back({px_of(i), py_of(d.charge[i]), px_of(i + 1), py_of(d.charge[i + 1])});
    if (mark >= 0 && std::isfinite(mark_soc) && shown.finger < 0 && mark > 0 && std::isfinite(d.charge_at(mark - 1)))
      pieces.push_back({px_of(mark - 1), py_of(d.charge_at(mark - 1)), px_of(mark), py_of(mark_soc)});
    for (int pass = 0; pass < 2; ++pass)
      for (const auto &l : pieces)
        line(layer, l.x1, l.y1, l.x2, l.y2, theme::color(pass == 0 ? theme::CARD : theme::INK),
             pass == 0 ? halo : width);
    if (mark >= 0 && std::isfinite(mark_soc)) {
      // Today a dotted line on to full (or empty), then the ring.
      const uint32_t until = shown.finger < 0 ? (d.full_at ? d.full_at : d.empty_at) : 0;
      if (until && d.span == eh::DAY) {
        const float x2 =
            std::min(float(left + w - 1), float(left) + slot * float(int64_t(until) - int64_t(d.t0)) / 3600.0f);
        const float y2 = py_of(d.full_at ? 100.0f : 0.0f), x1 = px_of(mark), y1 = py_of(mark_soc);
        const float len = std::hypot(x2 - x1, y2 - y1), stepx = (x2 - x1) / std::max(1.0f, len),
                    stepy = (y2 - y1) / std::max(1.0f, len);
        const int dot = std::max(2, width), gap = dot * 3;
        for (float t = gap; t < len; t += gap)
          fill_rect(layer, int(x1 + stepx * t) - dot / 2, int(y1 + stepy * t) - dot / 2, int(x1 + stepx * t) + dot / 2,
                    int(y1 + stepy * t) + dot / 2, theme::color(theme::INK), LV_OPA_60, LV_RADIUS_CIRCLE);
      }
      lv_draw_rect_dsc_t ring;
      lv_draw_rect_dsc_init(&ring);
      ring.bg_color = theme::color(theme::CARD);
      ring.radius = LV_RADIUS_CIRCLE;
      ring.border_color = theme::color(theme::INK);
      ring.border_width = std::max(2, ui::px(3));
      const int r = std::max(4, ui::px(6));
      lv_area_t at = {int32_t(px_of(mark) - r), int32_t(py_of(mark_soc) - r), int32_t(px_of(mark) + r),
                      int32_t(py_of(mark_soc) + r)};
      lv_draw_rect(layer, &ring, &at);
    }
  }
}

static void show_finger(int finger);
static void touch(lv_event_t *e) {
  const auto code = lv_event_get_code(e);
  if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
    show_finger(-1);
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
    lv_obj_add_event_cb(hit, row_key, LV_EVENT_SHORT_CLICKED, const_cast<eh::Row *>(&r));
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
static void storage_panel(lv_obj_t *root, const eh::Data &d, int px, int py, int pw, int ph, const lv_font_t *tab_font,
                          const lv_font_t *word_font, const lv_font_t *big) {
  using namespace screen_text;
  const bool h24 = screen_settings::current.clock_24h != 0;
  const int ip = ui::px(18), word_h = line_h(word_font);
  int y = py + ip;
  kit::words(root, tr(txt::energy_history_storage), {.x = px + ip, .y = y, .w = pw - 2 * ip, .font = tab_font});
  y += line_h(tab_font) + ui::px(14);
  auto pct = [](float v) { return history_view::number(std::round(v), 0, "") + percent_sign(); };
  if (eh::today(d) && std::isfinite(d.soc_now)) {
    const int bw = pw - 2 * ip - ui::px(10), bh = std::max(line_h(big) + ui::px(16), ui::px(56));
    auto *shell = kit::box(root, {{px + ip, y, bw, bh}, theme::CARD, ui::px(14)});
    lv_obj_set_style_border_width(shell, std::max(2, ui::px(2)), 0);
    lv_obj_set_style_border_color(shell, theme::color(theme::INK), 0);
    kit::box(root, {{px + ip + bw + ui::px(2), y + bh / 2 - ui::px(11), ui::px(6), ui::px(22)}, theme::INK, ui::px(3)});
    const int inner = bw - ui::px(10),
              fill_w = std::max(ui::px(12), int(inner * std::clamp(d.soc_now, 0.0f, 100.0f) / 100.0f));
    auto *level = kit::box(
        root, {{px + ip + ui::px(5), y + ui::px(5), fill_w, bh - ui::px(10)}, theme::ENERGY_BATTERY_OUT, ui::px(10)});
    const std::string soc = pct(d.soc_now);
    const int sw = width_of(soc, big) + 2;
    // On the fill where it is wide enough to hold the number, after it where it is not.
    const bool inside = fill_w >= sw + ui::px(24);
    kit::words(root, soc,
               {.x = inside ? px + ip + ui::px(16) : px + ip + ui::px(5) + fill_w + ui::px(12),
                .y = y + (bh - line_h(big)) / 2,
                .w = sw,
                .font = big,
                .ink = inside ? theme::ON_ACCENT : theme::INK});
    y += bh + ui::px(12);
    std::string held;
    if (std::isfinite(d.capacity))
      held = fill(fill(txt::energy_history_of, "stored", eh::kwh(d.soc_now / 100.0f * d.capacity, false)), "capacity",
                  eh::kwh(d.capacity));
    const std::string state = eh::storage_state(d);
    std::string now_line = held;
    if (!state.empty()) {
      now_line += (now_line.empty() ? "" : " · ") + state;
      if (std::isfinite(d.power)) now_line += " " + history_view::number(std::fabs(d.power) / 1000.0f, 1, "kW");
    }
    if (!now_line.empty()) {
      kit::words(root, now_line, {.x = px + ip, .y = y, .w = pw - 2 * ip, .font = word_font, .ink = theme::MUTED});
      y += word_h + ui::px(4);
    }
    const std::string until = eh::storage_until(d, h24);
    if (!until.empty()) {
      kit::words(root, until, {.x = px + ip, .y = y, .w = pw - 2 * ip, .font = word_font});
      y += word_h;
    }
    y += ui::px(20);
  }
  const auto items = eh::legend(d, -1, h24);  // charged, discharged: the totals a finger changes
  struct Part {
    uint16_t name;
    float value;
    theme::Role role;
  };
  auto section = [&](size_t item, const Part(&parts)[2]) {
    if (item >= items.size()) return;
    kit::words(root, items[item].name, {.x = px + ip, .y = y, .w = pw / 2, .font = word_font});
    shown.legend_values.push_back(
        kit::words(root, items[item].value,
                   {.x = px + pw / 2, .y = y, .w = pw / 2 - ip, .font = word_font, .align = LV_TEXT_ALIGN_RIGHT}));
    y += word_h + ui::px(8);
    float total = 0;
    for (const auto &p : parts) total += std::isfinite(p.value) ? std::max(0.0f, p.value) : 0.0f;
    const int bar_w = pw - 2 * ip, bar_h = ui::px(10);
    int bx = px + ip;
    // Nothing went in (or out): the empty track, as a battery's own bar shows it, so the section keeps its shape.
    if (total <= 0) shown.period_only.push_back(kit::box(root, {{bx, y, bar_w, bar_h}, theme::GRID, bar_h / 2}));
    for (const auto &p : parts) {
      const int w = total > 0 && std::isfinite(p.value) ? int(bar_w * std::max(0.0f, p.value) / total) : 0;
      if (w > 2) shown.period_only.push_back(kit::box(root, {{bx, y, w - 2, bar_h}, p.role, bar_h / 2}));
      bx += w;
    }
    y += bar_h + ui::px(10);
    for (const auto &p : parts) {
      if (!std::isfinite(p.value)) continue;
      const int dot = std::max(6, ui::px(10));
      auto *disc = kit::box(root, {{px + ip, y + (word_h - dot) / 2, dot, dot}, p.role, LV_RADIUS_CIRCLE});
      theme::rim(disc, true);
      shown.period_only.push_back(disc);
      shown.period_only.push_back(kit::words(
          root, tr(p.name), {.x = px + ip + dot * 2, .y = y, .w = pw / 2, .font = word_font, .ink = theme::MUTED}));
      const std::string share = total > 0 ? " · " + pct(100.0f * std::max(0.0f, p.value) / total) : "";
      shown.period_only.push_back(
          kit::words(root, eh::kwh(p.value) + share,
                     {.x = px + pw / 2, .y = y, .w = pw / 2 - ip, .font = word_font, .align = LV_TEXT_ALIGN_RIGHT}));
      y += word_h + ui::px(5);
    }
    y += ui::px(16);
  };
  section(0, {{txt::energy_history_from_sun, d.split[0], theme::ENERGY_SOLAR},
              {txt::energy_history_from_grid, d.split[1], theme::ENERGY_GRID}});
  section(1, {{txt::energy_history_to_home, d.split[2], theme::ACCENT},
              {txt::energy_history_to_grid, d.split[3], theme::ENERGY_RETURN}});
  if (d.coverage >= 0 && y + word_h < py + ph - ip) {
    shown.period_only.push_back(kit::words(root, fill(txt::energy_history_covered, "percent", pct(d.coverage)),
                                           {.x = px + ip, .y = y, .w = pw - 2 * ip, .font = word_font}));
    y += word_h + ui::px(5);
  }
  std::string facts;
  if (std::isfinite(d.cycles))
    facts =
        std::string(tr(txt::energy_history_cycles)) + " " + history_view::number(d.cycles, d.cycles < 10 ? 1 : 0, "");
  if (d.efficiency >= 0)
    facts += std::string(facts.empty() ? "" : " · ") + tr(txt::energy_history_efficiency) + " " + pct(d.efficiency);
  if (!facts.empty() && y + word_h < py + ph - ip) {
    shown.period_only.push_back(
        kit::words(root, facts, {.x = px + ip, .y = y, .w = pw - 2 * ip, .font = word_font, .ink = theme::MUTED}));
    y += word_h + ui::px(16);
  }
  if (d.batteries.size() > 1 && y + line_h(tab_font) < py + ph - ip) {
    kit::words(root, tr(txt::energy_history_batteries), {.x = px + ip, .y = y, .w = pw - 2 * ip, .font = tab_font});
    y += line_h(tab_font) + ui::px(10);
    for (const auto &b : d.batteries) {
      if (y + word_h + ui::px(14) > py + ph - ip) break;
      kit::words(root, b.name, {.x = px + ip, .y = y, .w = pw / 2, .font = word_font});
      std::string right = std::isfinite(b.soc) ? pct(b.soc) : "--";
      if (std::isfinite(b.capacity)) right += " · " + eh::kwh(b.capacity);
      kit::words(root, right,
                 {.x = px + pw / 2,
                  .y = y,
                  .w = pw / 2 - ip,
                  .font = word_font,
                  .ink = theme::MUTED,
                  .align = LV_TEXT_ALIGN_RIGHT});
      y += word_h + ui::px(4);
      const int bar_w = pw - 2 * ip, bar_h = ui::px(8);
      kit::box(root, {{px + ip, y, bar_w, bar_h}, theme::GRID, bar_h / 2});
      if (std::isfinite(b.soc))
        kit::box(root, {{px + ip, y, std::max(bar_h, int(bar_w * std::clamp(b.soc, 0.0f, 100.0f) / 100.0f)), bar_h},
                        theme::ENERGY_BATTERY_OUT,
                        bar_h / 2});
      y += bar_h + ui::px(14);
    }
  }
}

void open(lv_obj_t *root) {
  shown = Open{};
  shown.root = root;
  // Its tile is the card's own entity and never changes: what changes is the app's answer, which builds it again.
  rt::card_shaped(rt::detail_sensor, rt::entity_shape);
  overlay_card::frame(root, overlay_card::graph);
  const int W = overlay_card::content_width(overlay_card::graph), H = overlay_card::screen_height(),
            pad = overlay_card::pad();
  const auto arrangement = eh::arrange(W, H, ui::mm(160));
  const bool h24 = screen_settings::current.clock_24h != 0;
  const lv_font_t *tab_font = rt::label_font ? rt::label_font : rt::detail_font;
  const lv_font_t *word_font = rt::control_font ? rt::control_font : rt::detail_font;
  const lv_font_t *small = rt::small_font ? rt::small_font : rt::detail_font;
  // The value font on every glass: the digit fonts (clock, setpoint, display) carry digits and a colon, no decimal
  // mark.
  const lv_font_t *big = rt::watch_value_font ? rt::watch_value_font : rt::detail_font;
  const int gap = ui::px(12);

  // The top bar: the back key, and the tabs or the name of the device or the group.
  const bool tabs = ask.what != eh::DEVICE && !(ask.what == eh::DEVICES && !ask.id.empty());
  panel_ask.what = eh::DEVICES;
  panel_ask.span = ask.span;
  panel_ask.back = ask.back;
  panel_ask.id.clear();
  panel_ask.page = 0;
  auto data = answer_to(ask);
  shown.data = data;
  std::string name = data && !data->name.empty() ? data->name : title_name;
  const auto bar = detail_bar::make(root, tabs ? "" : name, {detail_bar::BACK, back_key});
  tell("back", bar.back);
  const auto bm = detail_bar::metrics();
  if (tabs) {
    // The tabs the house has (Home Assistant's Energy settings, `tb`): no Solar without solar, no Storage without a
    // battery (docs/ENERGY_HISTORY.md, "Tabs").
    const auto whats = eh::tabs_of(house_tabs);
    const int count = int(whats.size());
    auto word_of = [](eh::What w) {
      using namespace screen_text;
      return tr(w == eh::SOLAR     ? txt::energy_solar
                : w == eh::STORAGE ? txt::energy_history_storage
                : w == eh::DEVICES ? txt::energy_history_devices
                                   : txt::energy_history_usage);
    };
    auto icon_of = [](eh::What w) -> uint32_t {
      return w == eh::SOLAR     ? 0xF0A72
             : w == eh::STORAGE ? 0xF0080
             : w == eh::DEVICES ? 0xF0241
                                : 0xF02DC;  // home, sun, battery, flash
    };
    const int tab_h = std::min(bm.key, line_h(tab_font) + ui::px(20));
    // The room beside the back key, to as far from the capsule's right end as the back key stands from its left.
    const int left = bm.x + bm.key + bm.gap, room = W - bm.x - left;
    // The words with room around each; where they do not fit, less room around them, then the small font (on a glass
    // 320 wide "Devices" stood past the capsule's end and the glass's); where four do not fit even so, each tab its
    // icon and the chosen one its word beside it.
    std::vector<int> widths(count);
    auto measure = [&](const lv_font_t *font, int around) {
      int sum = 0;
      for (int i = 0; i < count; ++i) {
        widths[i] = width_of(word_of(whats[i]), font) + 2 * around;
        sum += widths[i];
      }
      return sum;
    };
    const lv_font_t *words_font = tab_font;
    int total = measure(words_font, ui::px(16));
    if (total > room) total = measure(words_font, std::max(ui::px(6), (room - measure(words_font, 0)) / (2 * count)));
    if (total > room) {
      words_font = small;
      total = measure(words_font, std::clamp((room - measure(words_font, 0)) / (2 * count), ui::px(4), ui::px(16)));
    }
    const lv_font_t *glyphs = rt::mini_icon_font ? rt::mini_icon_font : detail_bar::icon_font;
    const bool icons = total > room && glyphs;
    bool chosen_word = true;
    if (icons) {
      // Each icon with room around it, the chosen one its word beside it: less room, then the small font, then the
      // chosen one's icon alone, until they fit.
      auto icon_total = [&](const lv_font_t *font, int around, bool word) {
        int sum = 0;
        for (int i = 0; i < count; ++i) {
          widths[i] = line_h(glyphs) + 2 * around;
          if (word && whats[i] == ask.what) widths[i] += ui::px(6) + width_of(word_of(whats[i]), font);
          sum += widths[i];
        }
        return sum;
      };
      words_font = tab_font;
      int around = ui::px(12);
      total = icon_total(words_font, around, true);
      while (total > room && around > ui::px(4)) total = icon_total(words_font, --around, true);
      if (total > room) {
        words_font = small;
        total = icon_total(words_font, around, true);
      }
      if (total > room) {
        chosen_word = false;
        total = icon_total(words_font, ui::px(10), false);
      }
    }
    // In the middle of the glass where the tabs fit there, else in the room beside the back key.
    int tx = W / 2 - total / 2;
    if (tx < left) tx = left + std::max(0, (room - total) / 2);
    for (int i = 0; i < count; ++i) {
      const eh::What w = whats[i];
      const bool on = ask.what == w;
      // The chosen tab is a key on the bar's capsule (a card's ground), the others its words.
      auto *tab = kit::box(root, {{tx, bm.y + (bm.key - tab_h) / 2, widths[i], tab_h}, theme::KEY, tab_h / 2});
      lv_obj_set_style_bg_opa(tab, on ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
      lv_obj_set_style_bg_opa(tab, LV_OPA_COVER, LV_STATE_PRESSED);
      lv_obj_set_style_bg_color(tab, theme::color(theme::KEY_PRESSED), LV_STATE_PRESSED);
      // On a glass of ink the key's grey is no shape: the chosen tab gets the rim a key has there (docs/PAPER.md).
      theme::rim(tab, on);
      lv_obj_add_flag(tab, LV_OBJ_FLAG_CLICKABLE);
      if (!on) lv_obj_add_event_cb(tab, tab_key, LV_EVENT_SHORT_CLICKED, reinterpret_cast<void *>(uintptr_t(w)));
      tell(std::string("tab-") + eh::WHAT_WORDS[w], tab);
      const theme::Role role = on ? theme::INK : theme::SUBTLE;
      if (icons) {
        const int gw = line_h(glyphs), word_w = on && chosen_word ? ui::px(6) + width_of(word_of(w), words_font) : 0;
        const int gx = (widths[i] - gw - word_w) / 2;
        kit::words(tab, tile_icon::utf8(icon_of(w)),
                   {.x = gx,
                    .y = (tab_h - line_h(glyphs)) / 2,
                    .w = gw,
                    .font = glyphs,
                    .ink = role,
                    .align = LV_TEXT_ALIGN_CENTER});
        if (word_w)
          kit::words(tab, word_of(w),
                     {.x = gx + gw + ui::px(6),
                      .y = (tab_h - line_h(words_font)) / 2,
                      .w = word_w - ui::px(6),
                      .font = words_font,
                      .ink = role});
      } else {
        auto *l = kit::words(tab, word_of(w),
                             {.w = widths[i], .font = words_font, .ink = role, .align = LV_TEXT_ALIGN_CENTER});
        lv_obj_center(l);
      }
      overlay_card::touchable(tab, tab_h);
      tx += widths[i];
    }
  }
  (void) bar;

  // The keys at the bottom, within a hand's reach: the period before, the four spans, the period after.
  const int key = bm.key, bottom = H - pad, keys_y = bottom - key;
  {
    const auto reach = overlay_card::reach(W, W - 2 * pad);
    const int seg_x = reach.x + key + gap, seg_w = reach.w - 2 * (key + gap);
    tell("earlier",
         step_to(root, {reach.x, keys_y, key, key}, CHEVRON_LEFT, ask.back < eh::max_back(ask.span), step_key, 0));
    tell("later", step_to(root, {reach.x + reach.w - key, keys_y, key, key}, CHEVRON_RIGHT, ask.back > 0, step_key, 1));
    auto *track = kit::box(root, {{seg_x, keys_y, seg_w, key}, theme::CARD, key / 2});
    theme::rim(track, true);
    const uint16_t ids[] = {screen_text::txt::energy_history_day, screen_text::txt::energy_history_week,
                            screen_text::txt::energy_history_month, screen_text::txt::energy_history_year};
    const int inset = std::max(3, key / 12), sw = (seg_w - 2 * inset) / 4;
    // The word in the key's font where four fit, else in the small font, else its first letter.
    int widest = 0;
    for (auto id : ids) widest = std::max(widest, width_of(screen_text::tr(id), word_font));
    const lv_font_t *seg_font = widest + ui::px(10) <= sw ? word_font : small;
    int widest_small = 0;
    for (auto id : ids) widest_small = std::max(widest_small, width_of(screen_text::tr(id), small));
    const bool letters = seg_font == small && widest_small + ui::px(2) > sw;
    if (letters) seg_font = word_font;
    for (int i = 0; i < 4; ++i) {
      const bool on = int(ask.span) == i;
      const int this_w = i == 3 ? seg_w - 2 * inset - 3 * sw : sw;
      auto *seg = kit::box(
          root,
          {{seg_x + inset + i * sw, keys_y + inset, this_w, key - 2 * inset}, theme::ACCENT, (key - 2 * inset) / 2});
      lv_obj_set_style_bg_opa(seg, on ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
      lv_obj_set_style_bg_opa(seg, LV_OPA_COVER, LV_STATE_PRESSED);
      if (!on) lv_obj_set_style_bg_color(seg, theme::color(theme::ACCENT_TINT), LV_STATE_PRESSED);
      lv_obj_add_flag(seg, LV_OBJ_FLAG_CLICKABLE);
      if (!on) lv_obj_add_event_cb(seg, span_key, LV_EVENT_SHORT_CLICKED, reinterpret_cast<void *>(uintptr_t(i)));
      tell(std::string("span-") + eh::SPAN_WORDS[i], seg);
      std::string word = screen_text::tr(ids[i]);
      if (letters) word = word.substr(0, (static_cast<unsigned char>(word[0]) & 0x80) ? 2 : 1);
      // The key's width as it was asked for: LVGL lays the key out only after this, so it would read 0 here.
      auto *l = kit::words(
          seg, word,
          {.w = this_w, .font = seg_font, .ink = on ? theme::ON_ACCENT : theme::INK, .align = LV_TEXT_ALIGN_CENTER});
      lv_obj_center(l);
      overlay_card::touchable(seg, key - 2 * inset);
    }
  }

  // The body between the bar and the keys.
  const int body_y = detail_bar::bottom() + gap, body_h = keys_y - gap - body_y;
  int panel_w = 0, panel_h = 0;
  if (wants_panel()) {
    if (arrangement == eh::PANEL) panel_w = std::min(ui::px(420), W / 3);
    else panel_h = body_h * 2 / 5;
  }
  const int main_w = W - 2 * pad - (panel_w ? panel_w + gap : 0), main_h = body_h - (panel_h ? panel_h + gap : 0);
  const int word_h = line_h(word_font), big_h = line_h(big);

  // The number and what it is made of: beside the graph on wide, low glass; above it otherwise, its legend at the
  // right while its lines fit beside the number (into half the gap above it) or, on narrow glass and for four layers
  // (the sun, the battery, the grid and a home meter's own), under it.
  const auto items = data ? eh::legend(*data, -1, h24) : std::vector<eh::Legend>{};
  const bool side = arrangement == eh::SIDE;
  // A big glass's panel says what the period is made of, with each source's share: there it is the legend, and the
  // number stands alone (the same sources beside it and in the panel were said twice).
  shown.panel_legend = wants_panel() && data && !data->totals.empty();
  const bool tall =
      arrangement == eh::TALL || (!side && int(items.size()) * (word_h + ui::px(2)) > word_h + big_h + gap / 2);
  shown.stacked_legend = side;
  int card_x = pad, card_y = body_y, card_w = main_w, card_h = main_h;
  const std::string period = data ? period_words(*data) : std::string();
  const std::string number = data ? number_of(*data, -1) : std::string("--");
  const std::string unit = data ? unit_of(*data, -1) : std::string("kWh");
  // `room` is the width the words over the number have: Storage's state after the period only where it fits there.
  auto number_row = [&](int x, int y, int room) {
    // The first that fits: the period with when the batteries are full (or empty), with what they do, the period alone.
    shown.label_words = period;
    if (data) {
      const std::string until = eh::storage_until(*data, h24);
      std::vector<std::string> choices;
      if (!until.empty()) choices.push_back(eh::period_label(*data) + " \u00B7 " + until);
      choices.push_back(period);
      choices.push_back(eh::period_label(*data));
      shown.label_words = choices.back();
      for (const auto &c : choices)
        if (width_of(c, word_font) + 2 <= room) {
          shown.label_words = c;
          break;
        }
    }
    shown.label = kit::words(root, shown.label_words,
                             {.x = x, .y = y, .w = std::max(1, room), .font = word_font, .ink = theme::MUTED});
    // The number, and its unit after it, moved along when a finger changes the number (place_unit).
    shown.number = kit::words(root, number, {.x = x, .y = y + word_h, .w = width_of(number, big) + 2, .font = big});
    lv_label_set_long_mode(shown.number, LV_LABEL_LONG_CLIP);
    lv_obj_set_width(shown.number, LV_SIZE_CONTENT);
    // Roboto's digits stand on the baseline a fifth of the line above the foot of the line: the unit stands there too.
    // As wide as its widest form: a finger on Storage changes "%" to "kWh" and back.
    shown.unit = kit::words(root, unit,
                            {.x = x,
                             .y = y + word_h + big_h - word_h - (big_h - word_h) / 5,
                             .w = std::max(width_of(unit, word_font), width_of("kWh", word_font)) + 2,
                             .font = word_font,
                             .ink = theme::MUTED});
    place_unit();
  };
  const int dot = std::max(6, ui::px(10)), column_gap = ui::px(16);
  auto line_width = [&](const eh::Legend &item, const lv_font_t *font, bool unit) {
    return (item.layer != -1 ? dot * 2 : 0) + width_of(item.name + " " + (unit ? item.value : bare(item.value)), font) +
           2;
  };
  // The legend's lines: one under the other, or in `columns` filled row by row, each a dot and its name and value (or
  // in `stacked` the name over its value). Where a line does not fit its column with its unit, every value gives it up.
  auto legend_lines = [&](int x, int y, int w, bool right, bool stacked, const lv_font_t *font, int columns = 1) {
    const int line = line_h(font), column_w = (w - (columns - 1) * column_gap) / columns;
    shown.bare_legend = false;
    for (const auto &item : items)
      if (!stacked && line_width(item, font, true) > column_w) shown.bare_legend = true;
    int ly = y, used = 0;
    for (size_t i = 0; i < items.size(); ++i) {
      const auto &item = items[i];
      const bool has_dot = item.layer != -1;
      lv_color_t c = theme::color(theme::SLATE);
      if (item.layer >= 0 && data && item.layer < int(data->layers.size())) c = paint(data->layers[item.layer]);
      if (item.layer == -3) c = theme::color(theme::ENERGY_REST);
      const std::string value = shown.bare_legend ? bare(item.value) : item.value;
      const std::string full = stacked ? item.name : item.name + " " + value;
      const int lead = has_dot ? dot * 2 : 0, tw = width_of(full, font) + 2, total = lead + tw;
      const int column = int(i) % columns, cx = x + column * (column_w + column_gap);
      if (column == 0 && i > 0) ly += stacked ? line + word_h + ui::px(6) : line + ui::px(2);
      const int lx = right ? cx + column_w - std::min(total, column_w) : cx;
      if (has_dot) {
        auto *d = kit::box(root, {{lx, ly + (line - dot) / 2, dot, dot}, theme::CARD, LV_RADIUS_CIRCLE});
        lv_obj_set_style_bg_color(d, c, 0);
        // A light tone on paper (the sun's) would vanish on the page: a ring keeps the dot a shape.
        theme::rim(d, true);
      }
      // The words take the column less the dot, so a long line ends in dots before the graph, never under it.
      auto *l = kit::words(root, full,
                           {.x = lx + lead,
                            .y = ly,
                            .w = std::max(1, std::min(tw, column_w - lead)),
                            .font = font,
                            .ink = theme::MUTED});
      if (stacked) {
        auto *v = kit::words(root, value, {.x = lx + lead, .y = ly + line, .w = column_w - lead, .font = word_font});
        shown.legend_values.push_back(v);
      } else {
        // At the left a finger's value, longer than the period's, may take the rest of the column.
        if (!right) lv_obj_set_width(l, std::max(1, column_w - lead));
        shown.legend_values.push_back(l);
      }
      used = ly - y + (stacked ? line + word_h + ui::px(6) : line + ui::px(2));
    }
    return used;
  };
  if (shown.panel_legend) {
    number_row(pad, body_y, main_w);
    card_y = body_y + word_h + big_h + ui::px(8);
    card_h = main_h - (card_y - body_y);
  } else if (side) {
    int widest = width_of(number, big) + width_of(unit, word_font) + ui::px(30);
    for (const auto &item : items)
      widest = std::max(widest, width_of(item.name + " " + item.value, small) + ui::px(26));
    const int lead = std::min(main_w * 2 / 5, std::max(ui::px(180), widest));
    number_row(pad, body_y, lead);
    // The legend beside the graph: each name over its value where the column is tall enough, else one line each in the
    // small font (a 480 x 320 glass holds two layers so, not three).
    const int small_h = line_h(small), top = body_y + word_h + big_h + ui::px(18);
    const int stacked_h = int(items.size()) * (small_h + word_h + ui::px(6));
    shown.stacked_legend = top + stacked_h <= body_y + main_h;
    legend_lines(pad, shown.stacked_legend ? top : top - ui::px(8), lead, false, shown.stacked_legend, small);
    card_x = pad + lead + gap;
    card_w = main_w - lead - gap;
  } else if (tall) {
    // Under the number the legend fills as many columns as its widest line allows, the rows as even as they go:
    // four layers stand two by two, so the graph keeps its height.
    int widest = 1;
    for (const auto &item : items) widest = std::max(widest, line_width(item, word_font, true));
    const int count = std::max(1, int(items.size()));
    int columns = std::clamp((main_w + column_gap) / (widest + column_gap), 1, count);
    columns = (count + (count + columns - 1) / columns - 1) / ((count + columns - 1) / columns);
    number_row(pad, body_y, main_w);
    const int used = legend_lines(pad, body_y + word_h + big_h + ui::px(10), main_w, false, false, word_font, columns);
    card_y = body_y + word_h + big_h + ui::px(10) + used + ui::px(8);
    card_h = main_h - (card_y - body_y);
  } else {
    // Beside the legend at the right: the words keep clear of its widest line.
    int widest = 0;
    for (const auto &item : items) widest = std::max(widest, line_width(item, word_font, true));
    number_row(pad, body_y, main_w - widest - ui::px(12));
    const int lines = int(items.size()) * (word_h + ui::px(2));
    legend_lines(pad, body_y + word_h + big_h - lines, main_w, true, false, word_font);
    card_y = body_y + word_h + big_h + ui::px(8);
    card_h = main_h - (card_y - body_y);
  }
  const int card_pad = ui::px(12);
  auto *card = kit::box(root, {{card_x, card_y, card_w, card_h}, theme::CARD, ui::px(22)});
  theme::rim(card, true);
  lv_obj_set_style_border_width(card, 1, 0);
  lv_obj_set_style_border_color(card, theme::color(theme::LINE), 0);

  auto status = [&](uint16_t id) {
    kit::words(root, screen_text::tr(id),
               {.x = card_x,
                .y = card_y + (card_h - word_h) / 2,
                .w = card_w,
                .font = word_font,
                .ink = theme::SUBTLE,
                .align = LV_TEXT_ALIGN_CENTER});
  };
  if (!data) {
    status(screen_text::txt::history_loading);
  } else if (data->error) {
    status(screen_text::txt::energy_history_empty);
  } else if (ask.what == eh::DEVICES) {
    // As many rows as the card holds at a finger's height each; the question changes when that is not what it asked.
    const int row_h = std::max(ui::touch_min(), line_h(tab_font) + ui::px(20));
    const int inner_h = card_h - 2 * card_pad, per = std::clamp(inner_h / row_h, 2, int(eh::MAX_ROWS));
    if (per != ask.per && ask.page == 0 && (data->pages > 1 || data->rows.size() >= ask.per)) {
      ask.per = uint8_t(per);
      request();
    }
    const bool paged = data->pages > 1;
    const int rail = paged ? key : 0, rail_gap = paged ? gap : 0;
    if (data->rows.empty()) status(screen_text::txt::energy_history_empty);
    rows(root, *data, card_x + card_pad, card_y + card_pad, card_w - 2 * card_pad - rail - rail_gap, inner_h, per);
    if (paged) {
      // The two keys at the ends of the rail and the page between them; on a card too short for two keys of a finger's
      // size and the page (480 x 320), the keys are drawn smaller and still take a finger's size of taps (touchable).
      const int rx = card_x + card_w - card_pad - rail;
      const int drawn = std::max(ui::px(24), std::min(rail, (inner_h - line_h(small) - ui::px(4)) / 2));
      const int kx = rx + (rail - drawn) / 2;
      tell("page-up", step_to(root, {kx, card_y + card_pad, drawn, drawn}, CHEVRON_UP, data->page > 0, page_key, 0));
      tell("page-down", step_to(root, {kx, card_y + card_h - card_pad - drawn, drawn, drawn}, CHEVRON_DOWN,
                                data->page + 1 < data->pages, page_key, 1));
      const std::string where = std::to_string(data->page + 1) + "/" + std::to_string(data->pages);
      kit::words(root, where,
                 {.x = rx - ui::px(8),
                  .y = card_y + card_h / 2 - line_h(small) / 2,
                  .w = rail + ui::px(16),
                  .font = small,
                  .ink = theme::MUTED,
                  .align = LV_TEXT_ALIGN_CENTER});
    }
  } else if (data->n == 0 || !std::any_of(data->series.begin(), data->series.end(), [](const std::vector<float> &s) {
               return std::any_of(s.begin(), s.end(), [](float v) { return std::isfinite(v); });
             })) {
    status(screen_text::txt::energy_history_empty);
  } else {
    // The graph: a line across at a round value with its number in the margin, the bars, the words under them.
    shown.scale = eh::scale(*data);
    const std::string line_text = eh::kwh(shown.scale.line, true);
    const int gutter = width_of(line_text, small) + ui::px(10), axis_h = line_h(small) + ui::px(6);
    shown.chart = kit::box(
        root,
        {{card_x + card_pad, card_y + card_pad, card_w - 2 * card_pad, card_h - 2 * card_pad - axis_h}, theme::CARD});
    lv_obj_set_style_bg_opa(shown.chart, LV_OPA_TRANSP, 0);
    lv_obj_add_flag(shown.chart, LV_OBJ_FLAG_CLICKABLE);
    shown.plot_x = gutter;
    shown.plot_w = card_w - 2 * card_pad - gutter;
    shown.plot_h = card_h - 2 * card_pad - axis_h - 1;
    // Storage: the base stands where the room above and below it share the plot as out and in share their kWh, and
    // the charge's scale takes a narrow margin at the right ("100%" at the top).
    const float span = shown.scale.top + shown.scale.bottom;
    shown.zero = span > 0 ? int(std::lround(shown.plot_h * shown.scale.top / span)) : shown.plot_h;
    const std::string full_word = std::string("100") + screen_text::percent_sign();
    const int charge_margin = data->charge.empty() ? 0 : width_of(full_word, small) + ui::px(6);
    shown.plot_w -= charge_margin;
    lv_obj_add_event_cb(shown.chart, draw, LV_EVENT_DRAW_MAIN, nullptr);
    tell("chart", shown.chart);
    lv_obj_add_event_cb(shown.chart, touch, LV_EVENT_PRESSED, nullptr);
    lv_obj_add_event_cb(shown.chart, touch, LV_EVENT_PRESSING, nullptr);
    lv_obj_add_event_cb(shown.chart, touch, LV_EVENT_RELEASED, nullptr);
    lv_obj_add_event_cb(shown.chart, touch, LV_EVENT_PRESS_LOST, nullptr);
    const float per_kwh = float(shown.zero) / shown.scale.top;
    const int plot_top = card_y + card_pad, base_y = plot_top + shown.zero;
    const int line_y = base_y - int(std::lround(shown.scale.line * per_kwh));
    if (shown.scale.line > 0)
      kit::words(root, line_text,
                 {.x = card_x + card_pad,
                  .y = line_y - line_h(small) / 2,
                  .w = gutter - ui::px(6),
                  .font = small,
                  .ink = theme::SUBTLE,
                  .align = LV_TEXT_ALIGN_RIGHT});
    if (shown.scale.line_below > 0) {
      const int below_y = base_y + int(std::lround(shown.scale.line_below * per_kwh));
      if (below_y + line_h(small) / 2 < plot_top + shown.plot_h)
        kit::words(root, eh::kwh(shown.scale.line_below, true),
                   {.x = card_x + card_pad,
                    .y = below_y - line_h(small) / 2,
                    .w = gutter - ui::px(6),
                    .font = small,
                    .ink = theme::SUBTLE,
                    .align = LV_TEXT_ALIGN_RIGHT});
    }
    if (charge_margin) {
      const int cx = card_x + card_pad + gutter + shown.plot_w + ui::px(6);
      kit::words(root, full_word,
                 {.x = cx,
                  .y = plot_top - line_h(small) / 2 + 1,
                  .w = charge_margin - ui::px(6),
                  .font = small,
                  .ink = theme::SUBTLE});
    }
    const int plot_left = card_x + card_pad + gutter;
    const float slot = float(shown.plot_w) / data->n;
    int widest = 0;
    for (const auto &l : eh::axis(*data, h24, [](int) { return true; }))
      widest = std::max(widest, width_of(l.second, small));
    auto fits = [&](int n) { return n * (widest + ui::px(10)) <= shown.plot_w; };
    for (const auto &l : eh::axis(*data, h24, fits)) {
      const int cx = plot_left + int(slot * (l.first + 0.5f)), lw = width_of(l.second, small) + 2;
      kit::words(root, l.second,
                 {.x = cx - lw / 2,
                  .y = card_y + card_h - card_pad - line_h(small),
                  .w = lw,
                  .font = small,
                  .ink = theme::SUBTLE,
                  .align = LV_TEXT_ALIGN_CENTER});
    }
  }

  // A big glass's panel: where the period's energy came from (or where the sun's went), and the devices that used it.
  if (panel_w || panel_h) {
    const int px = panel_w ? pad + main_w + gap : pad, py = panel_w ? body_y : body_y + main_h + gap;
    const int pw = panel_w ? panel_w : W - 2 * pad, ph = panel_w ? body_h : panel_h;
    auto *panel =
        kit::box(root, {.at = {px, py, pw, ph}, .ground = theme::CARD, .radius = ui::px(22), .line = theme::LINE});
    theme::rim(panel, true);
    const int ip = ui::px(18), title_h = line_h(tab_font);
    int y = py + ip;
    if (data && ask.what == eh::STORAGE) {
      storage_panel(root, *data, px, py, pw, ph, tab_font, word_font, big);
    } else if (data && !data->totals.empty()) {
      kit::words(root,
                 screen_text::tr(ask.what == eh::SOLAR ? screen_text::txt::energy_solar
                                                       : screen_text::txt::energy_history_usage),
                 {.x = px + ip, .y = y, .w = pw - 2 * ip, .font = tab_font});
      y += title_h + ui::px(10);
      float sum = 0;
      for (float t : data->totals) sum += std::max(0.0f, t);
      int bx = px + ip;
      const int bar_w = pw - 2 * ip, bar_h = ui::px(12);
      for (size_t l = 0; l < data->totals.size(); ++l) {
        const int w = sum > 0 ? int(bar_w * std::max(0.0f, data->totals[l]) / sum) : 0;
        if (w > 2) {
          auto *seg = kit::box(root, {{bx, y, w - 2, bar_h}, theme::CARD, bar_h / 2});
          lv_obj_set_style_bg_color(seg, paint(data->layers[l]), 0);
        }
        bx += w;
      }
      y += bar_h + ui::px(10);
      for (const auto &item : items) {
        const int line = line_h(word_font);
        kit::words(root, item.name, {.x = px + ip, .y = y, .w = pw / 2, .font = word_font, .ink = theme::MUTED});
        auto *v =
            kit::words(root, share_line(*data, item, -1),
                       {.x = px + pw / 2, .y = y, .w = pw / 2 - ip, .font = word_font, .align = LV_TEXT_ALIGN_RIGHT});
        if (shown.panel_legend) shown.legend_values.push_back(v);
        y += line + ui::px(4);
      }
      y += ui::px(14);
    }
    if (ask.what != eh::STORAGE) {
      kit::words(root, screen_text::tr(screen_text::txt::energy_history_devices),
                 {.x = px + ip, .y = y, .w = pw - 2 * ip, .font = tab_font});
      y += title_h + ui::px(8);
      const int row_h = std::max(ui::touch_min(), title_h + ui::px(24));
      const int room = py + ph - ip - y, count = std::clamp(room / row_h, 0, int(eh::MAX_ROWS));
      if (count > 0) {
        shown.panel = answer_to(panel_ask);
        if (shown.panel) rows(root, *shown.panel, px + ip, y, pw - 2 * ip, count * row_h, count);
        if (panel_ask.per != count) {
          panel_ask.per = uint8_t(count);
          send(panel_ask);
        }
      }
    }
  }

  if ((!data || (wants_devices() && !answer_to(panel_ask))) && esphome::millis() - asked_at > 3000) request();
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
