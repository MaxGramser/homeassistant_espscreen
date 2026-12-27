// The clock tile's own page (module clock_page, docs/CLOCK_FACES.md "The clock's page"): its header says what
// it shows. Drawn with LVGL from clock_page.h's figures and plan, in the board's own fonts (the largest digit step that
// fits, never one of its own), the detail bar of every page a tap opens and the pager of every page that holds more
// than fits (page_bar.h). Every size comes from ui::px and ui::mm and the room on the glass, never from a board. What
// proves it: tests/test_clock_page.cpp (the figures, the plan); tools/render/clock_detail_study.py drew its design.
#define SD_GLOBALS_ELSEWHERE  // the globals of the headers are main.cpp's (sd_global.h)
#include "esphome/core/log.h"
#include "runtime_tiles.h"
#ifdef SD_MOD_CLOCK_PAGE
#include <algorithm>
#include <cmath>
#include <ctime>
#include <vector>
#include "clock_page.h"
#include "detail_bar.h"
#include "page_bar.h"
#include "module_clock_page.h"

namespace clock_view {
namespace rt = runtime_tiles;
namespace cp = clock_page;
using rt::Tile;
using rt::fill;
using rt::plural;
using rt::tr;
namespace txt = rt::txt;

static int page = 0;  // the page on the glass
static int pages = 1;
static unsigned shown = ~0u;  // the tile the page belongs to
static int second_now = 0;    // the seconds the scale shows
static lv_obj_t *seconds = nullptr, *scale = nullptr;

// ---- the zone, as the screen's time keeps it (Home Assistant's time zone, set with the time)
static int32_t offset_at(int64_t epoch) {
  const time_t t = static_cast<time_t>(epoch);
  struct tm tm{};
  localtime_r(&t, &tm);
  const int64_t local = cp::days_from_civil(tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday) * 86400 + tm.tm_hour * 3600 +
                        tm.tm_min * 60 + tm.tm_sec;
  return static_cast<int32_t>(local - epoch);
}

static std::string zone_name(int64_t epoch, bool &summer) {
  const time_t t = static_cast<time_t>(epoch);
  struct tm tm{};
  localtime_r(&t, &tm);
  summer = tm.tm_isdst > 0;
  char name[16] = {};
  strftime(name, sizeof name, "%Z", &tm);
  // A zone written as an offset alone ("<+0530>", "+0530") says nothing the UTC offset does not.
  return name[0] == '+' || name[0] == '-' || name[0] == '<' ? std::string() : std::string(name);
}

static std::string day_month(int64_t local_epoch) {
  const auto c = cp::civil_from_days(local_epoch >= 0 ? local_epoch / 86400 : (local_epoch - 86399) / 86400);
  return fill(fill(txt::date_day_month, "day", std::to_string(c.day)), "month",
              tr(txt::date_months_short + c.month - 1));
}

// ---- the board's fonts
struct Fonts {
  const lv_font_t *label, *note, *note_big, *headline, *value;
  std::vector<const lv_font_t *> digits;
};

static int line(const lv_font_t *f) { return f ? lv_font_get_line_height(f) : 0; }
static void digit_box(const lv_font_t *f, int &top, int &h) {
  lv_font_glyph_dsc_t g;
  if (f && lv_font_get_glyph_dsc(f, &g, '0', 0) && g.box_h > 0) {
    h = g.box_h;
    top = line(f) - f->base_line - g.box_h - g.ofs_y;
    return;
  }
  h = line(f) * 7 / 10;
  top = (line(f) - h) / 2;
}

static int digit_height(const lv_font_t *f) {
  int t, h;
  digit_box(f, t, h);
  return h;
}

static Fonts fonts() {
  Fonts f{rt::label_font, rt::small_font, rt::control_font, rt::watch_font, rt::watch_value_font, {}};
  for (auto *d : {rt::display_font, rt::tile_font, rt::large_setpoint_font, rt::setpoint_font, rt::clock_font,
                  rt::watch_value_font})
    if (d && std::find(f.digits.begin(), f.digits.end(), d) == f.digits.end() && line(d) >= ui::px(16))
      f.digits.push_back(d);
  std::sort(f.digits.begin(), f.digits.end(), [](auto *a, auto *b) { return digit_height(a) > digit_height(b); });
  return f;
}

static int width(const std::string &s, const lv_font_t *f) { return f ? rt::text_width(s, f) : 0; }

// ---- colours: the page's roles
struct Tones {
  uint32_t page, card, ink, soft, tick, accent, track, green, moon_dark, moon_lit;
};

static Tones tones() {
  Tones k;
  k.page = theme::hex(theme::PAGE);
  k.card = theme::hex(theme::CARD);
  k.ink = theme::hex(theme::INK);
  k.soft = theme::hex(theme::MUTED);
  k.tick = theme::hex(theme::TRACK);
  k.track = theme::hex(theme::TRACK);
  k.accent = theme::foreground(theme::ha::ORANGE);
  k.green = theme::foreground(theme::ha::GREEN);
  k.moon_dark = theme::mix(k.ink, k.card, 40);
  k.moon_lit = theme::hex(theme::CLOCK_GOLD);
  return k;
}

// ---- drawing helpers
static lv_obj_t *room(lv_obj_t *parent, int x, int y, int w, int h) {
  auto *o = kit::box(parent, {{x, y, w, h}, 0});
  lv_obj_set_style_bg_opa(o, LV_OPA_TRANSP, 0);
  return o;
}

// A card as every card is dressed (its paper and its hairline).
static lv_obj_t *card(lv_obj_t *parent, int x, int y, int w, int h) {
  auto *o = room(parent, x, y, w, h);
  // the card's own paper: the room's local colour and opacity go, so the paint's show
  lv_obj_remove_local_style_prop(o, LV_STYLE_BG_COLOR, 0);
  lv_obj_remove_local_style_prop(o, LV_STYLE_BG_OPA, 0);
  lv_obj_add_style(o, theme::style(theme::Paint::card), 0);
  lv_obj_set_style_border_width(o, 1, 0);
  lv_obj_set_style_radius(o, ui::px(ui::large() ? 18 : 12), 0);
  return o;
}

// Digits whose visible top is at y.
static lv_obj_t *digits(lv_obj_t *p, const std::string &s, int x, int y, int w, const lv_font_t *f, uint32_t color) {
  int t, h;
  digit_box(f, t, h);
  return kit::words(p, s, {.x = x, .y = y - t, .w = w, .font = f, .ink = color});
}

// A layer painted in its draw event: lines and dots, as the clock faces paint.
struct Paint {
  struct Mark {
    bool dot;
    float x1, y1, x2, y2;
    int w;
    uint32_t c;
    bool round;
  };
  std::vector<Mark> marks;
  void line(float x1, float y1, float x2, float y2, int w, uint32_t c, bool round = true) {
    marks.push_back({false, x1, y1, x2, y2, std::max(1, w), c, round});
  }
  void dot(float x, float y, float r, uint32_t c) { marks.push_back({true, x, y, r, 0, 0, c, false}); }
};

static void paint_draw(lv_event_t *e) {
  auto *p = static_cast<Paint *>(lv_event_get_user_data(e));
  auto *layer = lv_event_get_layer(e);
  lv_area_t a;
  lv_obj_get_coords(static_cast<lv_obj_t *>(lv_event_get_target(e)), &a);
  for (const auto &m : p->marks) {
    if (m.dot) {
      lv_draw_rect_dsc_t d;
      lv_draw_rect_dsc_init(&d);
      d.bg_color = lv_color_hex(m.c);
      d.bg_opa = LV_OPA_COVER;
      d.radius = LV_RADIUS_CIRCLE;
      const int r = std::max(1, (int) std::lround(m.x2)), x = a.x1 + (int) std::lround(m.x1),
                y = a.y1 + (int) std::lround(m.y1);
      lv_area_t q{x - r, y - r, x + r - 1, y + r - 1};
      lv_draw_rect(layer, &d, &q);
      continue;
    }
    lv_draw_line_dsc_t d;
    lv_draw_line_dsc_init(&d);
    d.color = lv_color_hex(m.c);
    d.width = m.w;
    d.opa = LV_OPA_COVER;
    d.round_start = d.round_end = m.round;
    d.p1.x = a.x1 + (lv_value_precise_t) m.x1;
    d.p1.y = a.y1 + (lv_value_precise_t) m.y1;
    d.p2.x = a.x1 + (lv_value_precise_t) m.x2;
    d.p2.y = a.y1 + (lv_value_precise_t) m.y2;
    lv_draw_line(layer, &d);
  }
}

static Paint &painter(lv_obj_t *o) {
  auto *p = new Paint();
  lv_obj_add_event_cb(o, paint_draw, LV_EVENT_DRAW_MAIN, p);
  lv_obj_add_event_cb(
      o, [](lv_event_t *e) { delete static_cast<Paint *>(lv_event_get_user_data(e)); }, LV_EVENT_DELETE, p);
  return *p;
}

// ---- the time: hours and minutes as large as the room takes, the seconds beside them in the accent, and a scale of 60
// ticks that fills with the minute's seconds. Returns the height it takes; `measure` draws nothing.
struct Scale {
  int ticks_w = 0, th = 0, width = 0;
  uint32_t accent = 0, ink = 0, tick = 0;
};

static Scale scale_look;
static void scale_draw(lv_event_t *e) {
  auto *layer = lv_event_get_layer(e);
  lv_area_t a;
  lv_obj_get_coords(static_cast<lv_obj_t *>(lv_event_get_target(e)), &a);
  const auto &s = scale_look;
  for (int i = 0; i < 60; ++i) {
    const float x = s.ticks_w / 2.f + (s.width - s.ticks_w) * i / 59.f;
    const bool now = i == second_now;
    lv_draw_line_dsc_t d;
    lv_draw_line_dsc_init(&d);
    d.color = lv_color_hex(i < second_now ? s.accent : now ? s.ink : s.tick);
    d.width = now ? s.ticks_w + 1 : s.ticks_w;
    d.opa = LV_OPA_COVER;
    d.round_start = d.round_end = true;
    d.p1.x = a.x1 + (lv_value_precise_t) x;
    d.p1.y = a.y1 + (lv_value_precise_t) (i % 5 == 0 || now ? 0 : s.th * 0.35f);
    d.p2.x = d.p1.x;
    d.p2.y = a.y1 + s.th;
    lv_draw_line(layer, &d);
  }
}

struct Clock {
  std::string time, secs, ampm, day, zone;
};

static int hero(lv_obj_t *p, const Fonts &f, const Tones &k, const Clock &c, int x, int y, int w, int cap, bool centred,
                bool measure) {
  const lv_font_t *big = nullptr, *sec = nullptr;
  for (auto *d : f.digits) {
    if (digit_height(d) > cap) continue;
    const lv_font_t *s = nullptr;
    for (auto *g : f.digits)
      if (digit_height(g) <= digit_height(d) * 42 / 100) {
        s = g;
        break;
      }
    if (!s) s = f.value;
    const int gap = std::max(ui::px(6), digit_height(d) / 10);
    if (width(c.time, d) + gap + std::max(width("00", s), width(c.ampm, f.note)) <= w) {
      big = d;
      sec = s;
      break;
    }
  }
  if (!big) {
    big = f.digits.empty() ? f.value : f.digits.back();
    sec = f.value;
  }
  const int dh = digit_height(big), gap = std::max(ui::px(6), dh / 10), tw = width(c.time, big);
  const int sw = std::max(width("00", sec), width(c.ampm, f.note));
  const int x0 = centred ? x + (w - tw - gap - sw) / 2 : x;
  int yy = y + dh + std::max(ui::px(10), dh / 5);
  const int th = std::max(ui::px(8), dh / 9);
  const int date_y = yy + th + ui::px(4) + std::max(ui::px(12), dh / 5);
  const int used = date_y + line(f.headline) + line(f.note_big) - y;
  if (measure) return used;
  digits(p, c.time, x0, y, tw + 2, big, k.ink);
  if (!c.ampm.empty()) kit::words(p, c.ampm, {.x = x0 + tw + gap, .y = y, .w = sw + 2, .font = f.note, .ink = k.soft});
  seconds = digits(p, c.secs, x0 + tw + gap, y + dh - digit_height(sec), sw + 2, sec, k.accent);
  scale_look = {std::max(2, (tw + gap + sw) / 150), th, tw + gap + sw, k.accent, k.ink, k.tick};
  scale = room(p, x0, yy, tw + gap + sw, th + 1);
  lv_obj_add_event_cb(scale, scale_draw, LV_EVENT_DRAW_MAIN, nullptr);
  const auto align = centred ? LV_TEXT_ALIGN_CENTER : LV_TEXT_ALIGN_LEFT;
  kit::words(p, c.day,
             {.x = centred ? x : x0,
              .y = date_y,
              .w = centred ? w : w - (x0 - x),
              .font = f.headline,
              .ink = k.ink,
              .align = align});
  kit::words(p, c.zone,
             {.x = centred ? x : x0,
              .y = date_y + line(f.headline),
              .w = centred ? w : w - (x0 - x),
              .font = f.note_big,
              .ink = k.soft,
              .align = align});
  return used;
}

// ---- how far the day, the week, the month and the year have come: four slim bars in a card
struct Part {
  std::string label, left;
  float done;
};

static int bar_height() { return std::max(ui::px(6), ui::mm(1)); }
static int progress_height(const Fonts &f) {
  const int pad = ui::px(ui::large() ? 18 : 10), row = line(f.label) + ui::px(6) + bar_height();
  return 2 * pad + 4 * row + 3 * ui::px(ui::large() ? 16 : 10);
}

static int progress(lv_obj_t *p, const Fonts &f, const Tones &k, const Part (&parts)[4], int x, int y, int w, int h) {
  const int pad = ui::px(ui::large() ? 18 : 10), row = line(f.label) + ui::px(6) + bar_height();
  int gap = ui::px(ui::large() ? 16 : 10);
  if (h > 2 * pad + 4 * row + 3 * gap) gap = (h - 2 * pad - 4 * row) / 3;
  const int need = 2 * pad + 4 * row + 3 * gap;
  auto *c = card(p, x, y, w, need);
  const int iw = w - 2 * pad - 2;
  for (int i = 0; i < 4; ++i) {
    const auto &r = parts[i];
    const int ry = pad + i * (row + gap);
    const std::string right = r.left + "  ·  " + screen_text::percent((int) std::lround(r.done * 100));
    const int rw = std::min(iw / 2 + iw / 4, width(right, f.note) + 2);
    kit::words(c, r.label, {.x = pad, .y = ry, .w = iw - rw - ui::px(6), .font = f.label, .ink = k.ink});
    kit::words(c, right,
               {.x = pad + iw - rw,
                .y = ry + line(f.label) - line(f.note),
                .w = rw,
                .font = f.note,
                .ink = k.soft,
                .align = LV_TEXT_ALIGN_RIGHT});
    const int by = ry + line(f.label) + ui::px(6);
    kit::box(c, {{pad, by, iw, bar_height()}, k.track, LV_RADIUS_CIRCLE});
    kit::box(c, {{pad, by, std::max(bar_height(), (int) (iw * std::clamp(r.done, 0.f, 1.f))), bar_height()},
                 k.accent,
                 LV_RADIUS_CIRCLE});
  }
  return need;
}

// ---- the facts
enum Mark : uint8_t { NONE, SYNCED, MOON, WEEKS, MONTHS, LEAP, DAYS };
struct Fact {
  std::string label, value, note;
  Mark mark;
};

struct Figures {
  cp::Facts f;
  float moon = 0;
};

static int fact_pad = 0;
static int pad_of() { return fact_pad ? fact_pad : ui::px(ui::large() ? 14 : 8); }
static int fact_height(const Fonts &f) { return 2 * pad_of() + line(f.label) + line(f.value) + line(f.note); }
static int fact_width(const Fonts &f, const std::vector<Fact> &facts) {
  int need = 0;
  for (const auto &x : facts)
    need = std::max({need, width(x.label, f.label), width(x.note, f.note), width(x.value, f.headline)});
  return need + 2 * pad_of() + 2;
}

static int columns_for(const Fonts &f, const std::vector<Fact> &facts, int w, int most) {
  const int gap = ui::px(ui::large() ? 12 : 6);
  for (int c = most; c > 1; --c)
    if ((w - (c - 1) * gap) / c >= fact_width(f, facts)) return c;
  return 1;
}

static void moon(lv_obj_t *p, int cx, int cy, int r, float lit, bool waxing, const Tones &k) {
  auto *o = room(p, cx - r - 1, cy - r - 1, 2 * r + 2, 2 * r + 2);
  auto &pa = painter(o);
  pa.dot(r + 1, r + 1, r, k.moon_dark);
  // the terminator is an ellipse of half width |1-2*lit| of the disc's: the lit part runs from it to the rim on the
  // sun's side
  const float e = 1 - 2 * lit;
  for (int yy = -r; yy <= r; ++yy) {
    const float half = std::sqrt(std::max(0.f, (float) r * r - (float) yy * yy));
    float from = e * half, to = half;
    if (!waxing) {
      from = -half;
      to = -e * half;
    }
    if (to - from > 0.5f) pa.line(r + 1 + from, r + 1 + yy, r + 1 + to, r + 1 + yy, 1, k.moon_lit, false);
  }
}

static void fact(lv_obj_t *p, const Fonts &f, const Tones &k, const Fact &x, const Figures &g, int cx, int cy, int cw,
                 int ch) {
  const int pad = pad_of();
  auto *c = card(p, cx, cy, cw, ch);
  const int iw = cw - 2 * pad - 2;
  kit::words(c, x.label, {.x = pad, .y = pad, .w = iw, .font = f.label, .ink = k.soft});
  const int y0 = ch - pad - line(f.value) - line(f.note);  // the value and its line stand at the card's foot
  int vx = pad;
  const lv_font_t *vf = width(x.value, f.value) > iw ? f.headline : f.value;
  if (x.mark == SYNCED) {
    const int d = std::max(ui::px(5), line(vf) / 7);
    painter(room(c, pad, y0, 2 * d + 2, line(f.value))).dot(d + 1, line(f.value) / 2.f, d, k.green);
    vx += 2 * d + ui::px(6);
  }
  kit::words(c, x.value,
             {.x = vx, .y = y0 + (line(f.value) - line(vf)) / 2, .w = iw - (vx - pad), .font = vf, .ink = k.ink});
  kit::words(c, x.note, {.x = pad, .y = y0 + line(f.value), .w = iw, .font = f.note, .ink = k.soft});
  // a card with room between its name and its value shows the fact as a picture there
  const int top = pad + line(f.label), space = y0 - top;
  const auto &a = g.f;
  if (x.mark >= WEEKS && space >= ui::px(ui::large() ? 44 : 26)) {
    auto *band = room(c, pad, top, iw, space);
    const float mid = space / 2.f, th = std::max(ui::px(10), space / 5);
    if (x.mark == WEEKS) {
      auto &pa = painter(band);
      for (int i = 0; i < a.weeks; ++i) {
        const float tx = 1 + (iw - 3) * i / float(a.weeks - 1);
        pa.line(tx, mid - th / 2, tx, mid + th / 2, std::max(2, iw / 140),
                i + 1 < a.week    ? k.soft
                : i + 1 == a.week ? k.accent
                                  : k.tick);
      }
    } else if (x.mark == MONTHS) {
      const int gap = ui::px(4), sw = (iw - 11 * gap) / 12;
      for (int i = 0; i < 12; ++i)
        kit::box(band, {{i * (sw + gap), (int) (mid - th / 2), sw, (int) th},
                        i + 1 < a.month    ? k.soft
                        : i + 1 == a.month ? k.accent
                                           : k.tick,
                        ui::px(3)});
    } else if (x.mark == DAYS) {
      const int bh = bar_height();
      kit::box(band, {{0, (int) mid - bh / 2, iw, bh}, k.track, LV_RADIUS_CIRCLE});
      kit::box(band, {{0, (int) mid - bh / 2, std::max(bh, iw * a.yday / a.ydays), bh}, k.accent, LV_RADIUS_CIRCLE});
    } else if (x.mark == LEAP) {
      // the four years of the cycle the year stands in, the leap year in the accent
      const int first = a.year - ((a.year % 4) + 3) % 4, cw4 = iw / 4, r = std::max(ui::px(5), (int) th / 2);
      const int yy = std::max(r, (int) mid - line(f.note) / 2);
      auto &pa = painter(band);
      for (int i = 0; i < 4; ++i) {
        const int year = first + i;
        pa.dot(cw4 * i + cw4 / 2.f, yy, r, cp::leap(year) ? k.accent : year == a.year ? k.ink : k.tick);
        kit::words(band, std::to_string(year),
                   {.x = cw4 * i,
                    .y = yy + r + ui::px(4),
                    .w = cw4,
                    .font = f.note,
                    .ink = year == a.year ? k.ink : k.soft,
                    .align = LV_TEXT_ALIGN_CENTER});
      }
    }
  }
  if (x.mark == MOON) {
    if (space >= ui::px(ui::large() ? 60 : 34))
      moon(c, cw / 2, top + space / 2, std::min(space * 4 / 10, iw / 4), g.moon, a.waxing, k);
    else {
      const int mr = std::min(line(f.value) / 2, ui::px(ui::large() ? 22 : 12));
      moon(c, cw - pad - mr - 1, y0 + line(f.value) / 2, mr, g.moon, a.waxing, k);
    }
  }
}

static void facts(lv_obj_t *p, const Fonts &f, const Tones &k, const std::vector<Fact> &list, const Figures &g, int x,
                  int y, int w, int h, int cols, int first, int count, int rows) {
  const int gap = ui::px(ui::large() ? 12 : 6), fh = fact_height(f);
  const int rh = std::max(fh, (h - (rows - 1) * gap) / rows), cw = (w - (cols - 1) * gap) / cols;
  for (int j = 0; j < count && first + j < (int) list.size(); ++j)
    fact(p, f, k, list[first + j], g, x + (j % cols) * (cw + gap), y + (j / cols) * (rh + gap), cw, rh);
}

// ---- what the page says now
static std::string two(int n) {
  char b[4];
  snprintf(b, sizeof b, "%02d", n);
  return b;
}

static void words(const esphome::ESPTime &now, Clock &c, Part (&parts)[4], std::vector<Fact> &list, Figures &g) {
  const int64_t epoch = now.timestamp;
  const int32_t offset = offset_at(epoch);
  g.f = cp::facts(cp::moment(epoch, offset));
  g.moon = g.f.moon;
  const auto &a = g.f;
  const bool h24 = screen_settings::current.clock_24h != 0;
  c.time = (h24 ? two(a.hour) : std::to_string(a.hour % 12 ? a.hour % 12 : 12)) + ":" + two(a.minute);
  c.secs = two(a.second);
  c.ampm = h24 ? "" : tr(a.hour < 12 ? txt::time_am : txt::time_pm);
  c.day = rt::date_text(now) + " " + std::to_string(a.year);
  bool summer = false;
  const std::string name = zone_name(epoch, summer);
  char utc[16];
  cp::utc_text(offset, utc, sizeof utc);
  cp::Change change;
  const bool changes = cp::next_change(epoch, offset_at, change);
  const std::string zone = name.empty() ? std::string(utc) : name + " · " + utc;
  c.zone = changes ? fill(summer ? txt::clock_page_zone_summer : txt::clock_page_zone_winter, "zone", zone) : zone;

  parts[0] = {tr(txt::clock_page_today),
              fill(fill(txt::clock_page_time_left, "hours", std::to_string(a.day_left_minutes / 60)), "minutes",
                   std::to_string(a.day_left_minutes % 60)),
              a.day_done};
  parts[1] = {tr(txt::clock_page_this_week),
              fill(fill(txt::clock_page_day_of, "n", std::to_string(a.weekday)), "total", "7"), a.week_done};
  parts[2] = {tr(txt::date_months + a.month - 1),
              fill(fill(txt::clock_page_day_of, "n", std::to_string(a.day)), "total", std::to_string(a.month_days)),
              a.month_done};
  parts[3] = {std::to_string(a.year), plural(txt::clock_page_days_left, a.year_days_left), a.year_done};

  list.clear();
  list.push_back({tr(txt::clock_page_week), std::to_string(a.week),
                  fill(txt::clock_page_week_note, "total", std::to_string(a.weeks)), WEEKS});
  list.push_back({tr(txt::clock_page_day_of_year), std::to_string(a.yday),
                  fill(txt::clock_page_of_total, "total", std::to_string(a.ydays)), DAYS});
  list.push_back({tr(txt::clock_page_month), std::to_string(a.month),
                  fill(fill(txt::clock_page_month_note, "month", tr(txt::date_months + a.month - 1)), "q",
                       std::to_string(a.quarter)),
                  MONTHS});
  list.push_back({tr(txt::clock_page_leap_year), tr(a.leap_year ? txt::clock_page_yes : txt::clock_page_no),
                  a.leap_year ? fill(txt::clock_page_year_days, "n", "366")
                              : fill(txt::clock_page_next_leap, "year", std::to_string(a.leap_next)),
                  LEAP});
  list.push_back({tr(txt::clock_page_zone), utc, name.empty() ? tr(txt::clock_page_same_all_year) : name, NONE});
  if (changes)
    list.push_back({tr(change.offset > offset ? txt::clock_page_summer_time : txt::clock_page_winter_time),
                    day_month(change.at + change.offset),
                    tr(change.offset > offset ? txt::clock_page_clock_forward : txt::clock_page_clock_back), NONE});
  else
    list.push_back(
        {tr(txt::clock_page_summer_time), tr(txt::clock_page_no_change), tr(txt::clock_page_same_all_year), NONE});
  if (rt::time_synced_ms) {
    const uint32_t minutes = (esphome::millis() - rt::time_synced_ms) / 60000;
    const std::string ago = minutes < 1    ? std::string(tr(txt::time_just_now))
                            : minutes < 60 ? fill(txt::time_minutes_ago, "n", std::to_string(minutes))
                                           : plural(txt::time_hours_ago, (int) (minutes / 60));
    list.push_back({tr(txt::clock_page_synced), ago, "Home Assistant", SYNCED});
  } else {
    list.push_back({tr(txt::clock_page_synced), tr(txt::clock_page_not_yet), "Home Assistant", NONE});
  }
  list.push_back({tr(txt::clock_page_unix), std::to_string(epoch), tr(txt::clock_page_unix_note), NONE});
  list.push_back({tr(txt::clock_page_moon), screen_text::percent((int) std::lround(a.moon * 100)),
                  fill(a.waxing ? txt::clock_page_waxing_full : txt::clock_page_waning_new, "date",
                       day_month(a.moon_next + offset)),
                  MOON});
}

static void turn(int step) {
  const int next = std::clamp(page + step, 0, pages - 1);
  if (next == page) return;
  page = next;
  rt::redraw_detail();
}

static void gesture(lv_event_t *) {
  const auto direction = lv_indev_get_gesture_dir(lv_indev_active());
  if (direction == LV_DIR_LEFT) turn(1);
  else if (direction == LV_DIR_RIGHT) turn(-1);
}

void start() {
  page = 0;
  shown = ~0u;
}

// What stands on it: the tile and its name, which of its pages is open, and the look its colours were taken from.
static uint32_t page_shape(const Tile &t) {
  rt::Fingerprint f;
  f.add(t.entity);
  f.write('|');
  f.add(t.name);
  f.write('|');
  f.add(std::to_string(page));
  f.write(theme::dark ? 'd' : 'l');
  return f.value;
}

void open(lv_obj_t *root, const Tile &t, unsigned index) {
  if (shown != index) {
    page = 0;
    shown = index;
  }
  seconds = scale = nullptr;
  const int W0 = overlay_card::screen_width(), H0 = overlay_card::screen_height();
  kit::place(root, {0, 0, W0, H0});
  lv_obj_set_style_pad_all(root, 0, 0);
  lv_obj_add_event_cb(root, gesture, LV_EVENT_GESTURE, nullptr);
  // No value of the tile stands on it: `second` moves it on and builds it again each minute (docs/CARD_PARTS.md).
  rt::card_shaped(t, page_shape);
  detail_bar::make(root, t.name.empty() ? std::string(tr(txt::clock_page_title)) : t.name,
                   {detail_bar::BACK, [](lv_event_t *) { rt::card_back(); }});
  const auto now = rt::now_time ? rt::now_time() : esphome::ESPTime{};
  if (!now.is_valid()) return;  // the time comes with Home Assistant; until then the page is its bar
  const Fonts f = fonts();
  const Tones k = tones();
  Clock c;
  Part parts[4];
  std::vector<Fact> list;
  Figures g;
  words(now, c, parts, list, g);
  second_now = g.f.second;

  const bool large = ui::large();
  const int m = ui::px(large ? 20 : 10), top = detail_bar::bottom() + ui::px(large ? 18 : 8), W = W0 - 2 * m;
  const bool wide = W0 >= H0 * 13 / 10 && W >= ui::mm(100);
  const int ph = progress_height(f);
  fact_pad = 0;
  // Wide glass with room for everything: one page.
  if (wide) {
    const int gap = ui::px(large ? 28 : 14), lw = W * 45 / 100, rw = W - lw - gap, avail = H0 - top - m;
    const int cols = columns_for(f, list, rw, 3), rows = ((int) list.size() + cols - 1) / cols,
              fg = ui::px(large ? 12 : 6);
    const int cap = (avail - ph) * 55 / 100, hh = hero(root, f, k, c, m, 0, lw, cap, false, true);
    if (rows * fact_height(f) + (rows - 1) * fg <= avail && hh + ui::px(12) + ph <= avail) {
      pages = 1;
      page = 0;
      hero(root, f, k, c, m, top + std::max(0, (avail - ph - hh) / 2), lw, cap, false, false);
      progress(root, f, k, parts, m, H0 - m - ph, lw, 0);
      facts(root, f, k, list, g, m + lw + gap, top, rw, avail, cols, 0, (int) list.size(), rows);
      return;
    }
  }
  // Elsewhere pages, each filling the glass above the pager.
  fact_pad = ui::px(large ? 11 : 6);
  const int avail = H0 - top - page_bar::height(), gap = ui::px(large ? 24 : 12), fg = ui::px(large ? 12 : 6);
  Fonts f2 = f;
  const auto rows_of = [&](const Fonts &x) { return std::max(1, (avail + fg) / (fact_height(x) + fg)); };
  {
    Fonts small = f;
    small.value = f.headline;
    if (rows_of(small) > rows_of(f)) f2 = small;
  }
  const int cols = columns_for(f2, list, W, 3), rows = rows_of(f2);
  const int bars_cap = (avail - ph - gap) * 60 / 100;
  const int hh = hero(root, f, k, c, m, 0, wide ? W * 48 / 100 : W, bars_cap, !wide, true);
  const auto plan = cp::plan(false, wide || hh + gap + ph <= avail, cols, rows);
  pages = plan.pages;
  page = std::clamp(page, 0, pages - 1);
  switch (cp::holds(plan, page)) {
    case cp::Holds::time_and_bars:
      if (wide) {
        const int lw = W * 48 / 100;
        hero(root, f, k, c, m, top + (avail - hh) / 2, lw, bars_cap, false, false);
        progress(root, f, k, parts, m + lw + gap, top + std::max(0, (avail - ph) / 2), W - lw - gap, 0);
      } else {
        const int y = top + (avail - hh - gap - ph) / 2;
        hero(root, f, k, c, m, y, W, bars_cap, true, false);
        progress(root, f, k, parts, m, y + hh + gap, W, 0);
      }
      break;
    case cp::Holds::time: {
      const int cap = avail * 55 / 100, h = hero(root, f, k, c, m, 0, W, cap, true, true);
      hero(root, f, k, c, m, top + (avail - h) / 2, W, cap, true, false);
      break;
    }
    case cp::Holds::bars: progress(root, f, k, parts, m, top, W, avail); break;
    default: {
      int first = 0, count = 0;
      cp::facts_on(plan, page, first, count);
      facts(root, f2, k, list, g, m, top, W, avail, cols, first, count, (count + cols - 1) / cols);
    }
  }
  page_bar::show(page_bar::make(root, turn), page, pages);
}

void second(bool new_minute) {
  if (!rt::detail_root || lv_obj_has_flag(rt::detail_root, LV_OBJ_FLAG_HIDDEN) || rt::detail_index != shown) return;
  const Tile *t = rt::detail_tile();
  if (!t || !t->is_clock()) return;
  if (new_minute) {
    rt::show_detail(rt::detail_index);
    return;
  }
  const auto now = rt::now_time ? rt::now_time() : esphome::ESPTime{};
  if (!now.is_valid() || !seconds) return;
  second_now = now.second;
  lv_label_set_text(seconds, two(now.second).c_str());
  if (scale) lv_obj_invalidate(scale);
}
}  // namespace clock_view
#endif
