// The screensaver's clock faces (module clock_faces, tier full; docs/SCREENSAVER.md, docs/MODULES.md): Glass, Classic
// and Bauhaus beside the digital clock every screen has. A lite screen compiles none of it, says no clock_faces in its
// hello, and ESP Screens sends it no face. Compiled on its own, as module_vacuum_card.cpp is: every header of this
// component lands in main.cpp, and on Xtensa the literal pool of one object file must stay within reach of all of its
// code (an S3 build of the Guition failed to link with the faces inline). runtime_tiles.h knows it by its header, and a
// face uses the clock's own fonts, words and row of entities.
//
// Every size follows the glass (its short side S, ui::mm) and every letter is one of the board's own font steps, the
// largest that fits. Glass and Classic stand still in the middle of the glass: the whole clock is drawn again every
// minute (apply_screen_settings), and Bauhaus gives one square a new shape every minute and the whole glass a new
// composition every ten. The seconds hand moves on its own every second (tick), redrawing only the strip it leaves and
// the strip it takes. A face without its minute hand (the face's option, off to start with on a still glass) shows its
// hour hand alone and is drawn again every ten minutes instead: Bauhaus's new composition, a step at a time.
#define SD_GLOBALS_ELSEWHERE  // the globals of the headers are main.cpp's (sd_global.h)
#include "esphome/core/defines.h"
#ifdef SD_MOD_CLOCK_FACES
#include "esphome/core/log.h"
#include <cstring>
#include "runtime_tiles.h"

namespace runtime_tiles {
namespace clock_faces {

constexpr float PI = 3.14159265f;

// ---- what a face paints in one draw event: lines with round or square ends and filled circles, in their order. Its
// lists are kept in PSRAM (roomy.h): the dots of a clock six cells wide are 1404 marks, which as a plain vector asked
// the memory inside the chip for 64 KB in one piece, and a screen without such a piece aborted as its page loaded (a
// Waveshare 7B on 0.76.0, 2026-12-12).
struct Paint {
  struct Mark {
    bool dot;
    float x1, y1, x2, y2;
    int w;
    uint32_t c;
    bool round;
    uint8_t opa = LV_OPA_COVER;
  };  // a dot: its middle x1, y1 and radius x2
  roomy::List<Mark> marks;
  // Filled triangles (a field, a hand's point), drawn first, under the marks.
  struct Tri {
    float x[3], y[3];
    uint32_t c;
  };
  roomy::List<Tri> tris;
  size_t moving = SIZE_MAX;  // the seconds hand's marks start here (tick moves them)
  void line(float x1, float y1, float x2, float y2, int w, uint32_t c, bool round = true) {
    marks.push_back({false, x1, y1, x2, y2, std::max(1, w), c, round});
  }
  // A line that lets what is under it show through: a hand's shadow.
  void shade(float x1, float y1, float x2, float y2, int w, uint32_t c, uint8_t opa) {
    marks.push_back({false, x1, y1, x2, y2, std::max(1, w), c, true, opa});
  }
  void dot(float x, float y, float r, uint32_t c) { marks.push_back({true, x, y, r, 0, 0, c, false}); }
  void tri(float x1, float y1, float x2, float y2, float x3, float y3, uint32_t c) {
    tris.push_back({{x1, x2, x3}, {y1, y2, y3}, c});
  }
};

inline void paint_draw(lv_event_t *e) {
  auto *p = static_cast<Paint *>(lv_event_get_user_data(e));
  auto *layer = lv_event_get_layer(e);
  lv_area_t a;
  lv_obj_get_coords(static_cast<lv_obj_t *>(lv_event_get_target(e)), &a);
  for (const auto &t : p->tris) {
    lv_draw_triangle_dsc_t d;
    lv_draw_triangle_dsc_init(&d);
    d.color = theme::rgb(t.c);
    d.opa = LV_OPA_COVER;
    for (int i = 0; i < 3; ++i) {
      d.p[i].x = a.x1 + (lv_value_precise_t) t.x[i];
      d.p[i].y = a.y1 + (lv_value_precise_t) t.y[i];
    }
    lv_draw_triangle(layer, &d);
  }
  for (const auto &m : p->marks) {
    if (m.dot) {
      lv_draw_rect_dsc_t d;
      lv_draw_rect_dsc_init(&d);
      d.bg_color = theme::rgb(m.c);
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
    d.color = theme::rgb(m.c);
    d.width = m.w;
    d.opa = m.opa;
    d.round_start = d.round_end = m.round;
    d.p1.x = a.x1 + (lv_value_precise_t) std::lround(m.x1);
    d.p1.y = a.y1 + (lv_value_precise_t) std::lround(m.y1);
    d.p2.x = a.x1 + (lv_value_precise_t) std::lround(m.x2);
    d.p2.y = a.y1 + (lv_value_precise_t) std::lround(m.y2);
    lv_draw_line(layer, &d);
  }
}

inline void paint_free(lv_event_t *e) { delete static_cast<Paint *>(lv_event_get_user_data(e)); }
// A layer the size of `parent` that draws its marks; the Paint goes with it.
inline Paint &painter(lv_obj_t *parent, lv_obj_t **made = nullptr) {
  auto *o = kit::room(parent, {0, 0, lv_pct(100), lv_pct(100)});
  auto *p = new Paint();
  lv_obj_add_event_cb(o, paint_draw, LV_EVENT_DRAW_MAIN, p);
  lv_obj_add_event_cb(o, paint_free, LV_EVENT_DELETE, p);
  if (made) *made = o;
  return *p;
}

inline int line_h(const lv_font_t *f) { return f ? lv_font_get_line_height(f) : 0; }
inline int digits_h(const lv_font_t *f) {
  int t = 0, h = 0;
  if (f) digit_box(f, t, h);
  return h;
}

// Digits centred on (cx, y) with their visible top at y.
inline void digits_at(lv_obj_t *p, const std::string &s, int cx, int y, const lv_font_t *f, uint32_t ink) {
  if (!f) return;
  int t, h;
  digit_box(f, t, h);
  const int w = text_width(s, f) + 2;
  saver_text(p, f, ink, {cx - w / 2, y - t, w, line_h(f)}, s);
}

inline void digits_mid(lv_obj_t *p, const std::string &s, int cx, int cy, const lv_font_t *f, uint32_t ink) {
  digits_at(p, s, cx, cy - digits_h(f) / 2, f, ink);
}

// The digit steps from large to small, the bedside step only where the board has one, then the two value fonts.
inline std::vector<const lv_font_t *> steps() {
  std::vector<const lv_font_t *> out;
  for (auto *f : {bedside_font, display_font, setpoint_font, clock_font, watch_value_font, watch_font})
    if (f && line_h(f) > 16 && std::find(out.begin(), out.end(), f) == out.end()) out.push_back(f);
  std::sort(out.begin(), out.end(), [](auto *a, auto *b) { return line_h(a) > line_h(b); });
  return out;
}

// The largest step whose `s` fits w and whose digits are at most h tall; the smallest one there is otherwise.
inline const lv_font_t *largest(const std::string &s, int w, int h) {
  const auto all = steps();
  for (auto *f : all)
    if (text_width(s, f) <= w && digits_h(f) <= h) return f;
  return all.empty() ? watch_font : all.back();
}

// The first of these fonts in which every text fits w.
inline const lv_font_t *fitting(std::initializer_list<const lv_font_t *> fonts, const std::vector<std::string> &texts,
                                int w) {
  const lv_font_t *last = nullptr;
  for (auto *f : fonts) {
    if (!f) continue;
    last = f;
    bool ok = true;
    for (const auto &t : texts) ok = ok && text_width(t, f) <= w;
    if (ok) return f;
  }
  return last;
}

// ---- colours: theme.h's roles, read by the face's own look (dark, light, or the screen's)
inline bool dark_look(const SaverFace &f) {
  return f.look == SaverFace::DARK || (f.look == SaverFace::FOLLOW && theme::dark);
}

// A face's tones in its own look, as the glass shows them (theme::clock).
struct Ink : theme::ClockTones {
  bool dark = false;
};

inline Ink ink(const SaverFace &f) {
  Ink k;
  k.dark = dark_look(f);
  static_cast<theme::ClockTones &>(k) = theme::clock(k.dark);
  return k;
}

// ---- where the hands stand. The hour and the minute hand move once a minute, when the clock is drawn again. A face
// without its minute hand (SaverFace::minute_hand, the face's own option) has its hour hand alone, which moves every
// ten minutes: it is drawn for the step it stands for (still_glass.h, clock_minute; an hour is a whole number of
// steps).
inline esphome::ESPTime stood(const SaverFace &f, esphome::ESPTime t) {
  if (f.hour_alone() && t.is_valid()) t.minute = static_cast<uint8_t>(still_glass::clock_minute(t.minute));
  return t;
}

inline float hour_angle(const esphome::ESPTime &t) { return (t.hour % 12 + t.minute / 60.f) * PI / 6; }
inline float minute_angle(const esphome::ESPTime &t) { return t.minute * PI / 30; }
inline float second_angle(int second) { return second * PI / 30; }

// The hands as the reference watch draws them: a thin stem out of the middle, then a capsule, white with a dark rim on
// a pale face; the seconds a thin orange line through the middle with a short tail, its marks last so tick can move it.
struct Hands {
  float cx, cy, hour, minute, second, tail;
  int blade, stem, sec;
  uint32_t hand, edge, accent, face;
  bool rim, seconds, minutes;
};

inline void second_marks(Paint &p, const Hands &h, int second) {
  p.marks.resize(std::min(p.marks.size(), p.moving));
  p.moving = p.marks.size();
  const float a = second_angle(second), dx = std::sin(a), dy = -std::cos(a);
  p.line(h.cx - dx * h.tail, h.cy - dy * h.tail, h.cx + dx * h.second, h.cy + dy * h.second, h.sec, h.accent);
  p.dot(h.cx, h.cy, h.blade * 0.42f, h.accent);
  p.dot(h.cx, h.cy, std::max(1.f, h.blade * 0.16f), h.face);
}

inline void hands(Paint &p, const Hands &h, const esphome::ESPTime &t) {
  auto hand = [&](float a, float len) {
    const float dx = std::sin(a), dy = -std::cos(a), stem = std::max<float>(ui::mm(2), len * 0.16f);
    if (h.rim) {
      const int rim = std::max(1, h.blade / 7);
      p.line(h.cx, h.cy, h.cx + dx * stem, h.cy + dy * stem, h.stem + 2 * rim, h.edge);
      p.line(h.cx + dx * stem, h.cy + dy * stem, h.cx + dx * len, h.cy + dy * len, h.blade + 2 * rim, h.edge);
    }
    p.line(h.cx, h.cy, h.cx + dx * stem, h.cy + dy * stem, h.stem, h.hand);
    p.line(h.cx + dx * stem, h.cy + dy * stem, h.cx + dx * len, h.cy + dy * len, h.blade, h.hand);
  };
  hand(hour_angle(t), h.hour);
  if (h.minutes) hand(minute_angle(t), h.minute);
  const float r = h.blade * 0.62f;
  if (h.rim) p.dot(h.cx, h.cy, r + std::max(1, h.blade / 7), h.edge);
  p.dot(h.cx, h.cy, r, h.hand);
  if (h.seconds) second_marks(p, h, t.second);
}

// ---- the face on the glass now, for tick: its hands' layer and how its seconds hand stands
inline lv_obj_t *hands_obj = nullptr;
inline Hands shown;
inline int shown_second = -1;
// The box the seconds hand covers at `second`, in the layer's own coordinates, a little grown for its ends and dots.
inline lv_area_t second_box(const Hands &h, int second) {
  const float a = second_angle(second), dx = std::sin(a), dy = -std::cos(a);
  const float x1 = h.cx - dx * h.tail, y1 = h.cy - dy * h.tail, x2 = h.cx + dx * h.second, y2 = h.cy + dy * h.second;
  const int grow = std::max(h.sec, h.blade) + 2;
  return {(int) std::floor(std::min({x1, x2, h.cx})) - grow, (int) std::floor(std::min({y1, y2, h.cy})) - grow,
          (int) std::ceil(std::max({x1, x2, h.cx})) + grow, (int) std::ceil(std::max({y1, y2, h.cy})) + grow};
}

// The seconds hand one step on in its layer `o`: the strip it leaves and the strip it takes drawn again, nothing else.
inline void move_hand(lv_obj_t *o, Paint &p, const Hands &h, int was, int second) {
  lv_area_t coords;
  lv_obj_get_coords(o, &coords);
  for (int s : {was, second}) {
    if (s < 0) continue;
    lv_area_t box = second_box(h, s);
    lv_area_move(&box, coords.x1, coords.y1);
    lv_obj_invalidate_area(o, &box);
  }
  second_marks(p, h, second);
}

// Every second (saver_tick): the seconds hand one step on, only its old and its new strip drawn again.
inline void tick_library(const esphome::ESPTime &t, bool saver);
void tick(const esphome::ESPTime &t) {
  tick_library(t, true);
  if (!hands_obj || !shown.seconds || !t.is_valid() || t.second == shown_second) return;
  auto *p = static_cast<Paint *>(lv_obj_get_user_data(hands_obj));
  if (!p) return;
  move_hand(hands_obj, *p, shown, shown_second, t.second);
  shown_second = t.second;
}

void forget() {
  hands_obj = nullptr;
  shown_second = -1;
}

inline void keep_hands(lv_obj_t *o, Paint &p, const Hands &h, const esphome::ESPTime &t) {
  lv_obj_set_user_data(o, &p);
  hands_obj = o;
  shown = h;
  shown_second = h.seconds && t.is_valid() ? t.second : -1;
}

// ---- Glass: the dial is the glass. The ticks follow its outline, inset; every board has square corners today, so the
// ring is a rectangle (GLASS_CORNER, the radius a board with rounded glass would give).
constexpr float GLASS_CORNER = 0;
inline float rect_sdf(float x, float y, float hx, float hy, float r) {
  const float qx = std::fabs(x) - (hx - r), qy = std::fabs(y) - (hy - r);
  return std::hypot(std::max(qx, 0.f), std::max(qy, 0.f)) + std::min(std::max(qx, qy), 0.f) - r;
}

// How far from the middle a ray at `theta` (clockwise from 12) leaves the ring.
inline float ring_edge(float theta, float hx, float hy, float r) {
  const float dx = std::sin(theta), dy = -std::cos(theta);
  float lo = 0, hi = hx + hy;
  for (int i = 0; i < 32; ++i) {
    const float m = (lo + hi) / 2;
    (rect_sdf(m * dx, m * dy, hx, hy, r) < 0 ? lo : hi) = m;
  }
  return lo;
}

struct Seg {
  float x1, y1, x2, y2, w;
};

// Whether a numeral's box, grown by `air`, touches a tick (sampled along it, half its width on either side).
inline bool touches(const std::vector<Seg> &ticks, float l, float t, float r, float b, float air) {
  for (const auto &s : ticks)
    for (int i = 0; i <= 12; ++i) {
      const float x = s.x1 + (s.x2 - s.x1) * i / 12, y = s.y1 + (s.y2 - s.y1) * i / 12, g = air + s.w / 2;
      if (x >= l - g && x <= r + g && y >= t - g && y <= b + g) return true;
    }
  return false;
}

inline void glass(lv_obj_t *stage, const SaverFace &f, const Ink &k, int W, int Hh, const esphome::ESPTime &now) {
  const int S = std::min(W, Hh);
  const float cx = W / 2.f, cy = Hh / 2.f;
  const float m = std::max<float>(ui::mm(2), S * 0.03f), hx = cx - m, hy = cy - m, r = GLASS_CORNER;
  const float major = S * 0.075f, minor = S * 0.034f;
  const int wmaj = std::max(3, (int) std::lround(S * 0.0095f)) | 1, wmin = std::max(1, (int) std::lround(S * 0.0042f));
  const int numerals = f.numerals;
  const lv_font_t *nf = numerals ? largest("12", W, (int) (S * (numerals == 4 ? 0.13f : 0.085f))) : nullptr;
  auto &p = painter(stage);
  std::vector<Seg> ticks;
  for (int i = 0; i < 60; ++i) {
    const float a = i * PI / 30, dx = std::sin(a), dy = -std::cos(a), e = ring_edge(a, hx, hy, r);
    const bool hour = i % 5 == 0;
    const int n = i / 5 == 0 ? 12 : i / 5;
    if (hour && nf && (numerals == 12 || n % 3 == 0)) continue;  // the numeral stands in its tick's place
    const float len = hour ? major : minor;
    const Seg s{cx + dx * e, cy + dy * e, cx + dx * (e - len), cy + dy * (e - len), (float) (hour ? wmaj : wmin)};
    ticks.push_back(s);
    p.line(s.x1, s.y1, s.x2, s.y2, hour ? wmaj : wmin, hour ? k.tick : k.minor, false);
  }
  // Each numeral starts just inside the short ticks and moves toward the middle until no tick comes within a clear gap:
  // on long glass the 12 is wider than the room between its neighbours.
  const float air = std::max<float>(ui::mm(1), S * 0.012f);
  if (nf)
    for (int n = 1; n <= 12; ++n) {
      if (numerals == 4 && n % 3) continue;
      const float a = n * PI / 6, dx = std::sin(a), dy = -std::cos(a), e = ring_edge(a, hx, hy, r);
      const std::string s = std::to_string(n);
      const float w = text_width(s, nf), h = digits_h(nf);
      float d = e - minor - air - (std::fabs(dx) * w / 2.f + std::fabs(dy) * h / 2.f);
      for (; d > 0; d -= 1) {
        const float x = cx + dx * d, y = cy + dy * d;
        if (!touches(ticks, x - w / 2, y - h / 2, x + w / 2, y + h / 2, air)) break;
      }
      digits_mid(stage, s, (int) std::lround(cx + dx * d), (int) std::lround(cy + dy * d), nf, k.ink);
    }
  if (!now.is_valid()) return;
  lv_obj_t *layer = nullptr;
  auto &hp = painter(stage, &layer);
  const float inner = std::min(hx, hy);
  const int blade = std::max(6, (int) std::lround(S * 0.036f));
  const Hands h{cx,
                cy,
                inner * 0.62f,
                inner - major * 0.35f,
                inner - minor * 0.4f,
                S * 0.06f,
                blade,
                std::max(3, blade / 3),
                std::max(2, (int) std::lround(S * 0.0055f)),
                k.hand,
                k.edge,
                k.accent,
                k.face,
                k.hands_rimmed,
                f.seconds && !screen_motion::still(),
                f.minute_hand};
  hands(hp, h, now);
  keep_hands(layer, hp, h, now);
}

// ---- Classic: a round dial, and beside it (long glass) or under it (standing glass) the day: its date large, the
// month, and the clock's row (the temperature and the entities) one to a line, as many as fit. On square glass the date
// stands in a window at 3, as on a watch.
inline void dial(lv_obj_t *stage, const SaverFace &f, const Ink &k, float cx, float cy, float R, bool window,
                 const esphome::ESPTime &now) {
  // The dial: a raised disc on a lit glass, and on paper, where it has the page's own tone, a rim of ink.
  theme::rim(
      kit::box(stage, {{(int) (cx - R), (int) (cy - R), (int) (2 * R), (int) (2 * R)}, k.raised, LV_RADIUS_CIRCLE}),
      true);
  auto &p = painter(stage);
  const float ro = R * 0.94f, major = R * 0.09f, minor = R * 0.045f;
  const int wmaj = std::max(3, (int) std::lround(R * 0.022f)) | 1, wmin = std::max(1, (int) std::lround(R * 0.008f));
  for (int i = 0; i < 60; ++i) {
    const float a = i * PI / 30, dx = std::sin(a), dy = -std::cos(a);
    const bool hour = i % 5 == 0;
    const float len = hour ? major : minor;
    p.line(cx + dx * ro, cy + dy * ro, cx + dx * (ro - len), cy + dy * (ro - len), hour ? wmaj : wmin,
           hour ? k.tick : k.minor, false);
  }
  const lv_font_t *nf = largest("12", (int) (2 * R), (int) (R * 0.15f));
  const float inset = ro - major - R * 0.07f;
  for (int n = 1; n <= 12; ++n) {
    if (window && n == 3) continue;
    const float a = n * PI / 6, dx = std::sin(a), dy = -std::cos(a);
    const std::string s = std::to_string(n);
    const float d = inset - (std::fabs(dx) * text_width(s, nf) / 2.f + std::fabs(dy) * digits_h(nf) / 2.f);
    digits_mid(stage, s, (int) std::lround(cx + dx * d), (int) std::lround(cy + dy * d), nf, k.ink);
  }
  if (window && now.is_valid() && now.day_of_week >= 1 && now.day_of_week <= 7 && label_font) {
    // The weekday and the day in a framed box in the place of 3, the day in the accent.
    const std::string day = tr(txt::date_weekdays_short + now.day_of_week - 1),
                      number = std::to_string(now.day_of_month);
    const int pad = ui::mm(1) + 2, space = text_width(" ", label_font);
    const int dw = text_width(day, label_font), nw = text_width(number, label_font);
    const int ww = dw + space + nw + 2 * pad + 4, wh = line_h(label_font) + pad;
    auto *o = kit::box(stage, {{(int) (cx + inset) - ww, (int) cy - wh / 2, ww, wh}, k.face, ui::mm(1)});
    lv_obj_set_style_border_width(o, std::max(1, wmin), 0);
    lv_obj_set_style_border_color(o, theme::rgb(k.minor), 0);
    saver_text(o, label_font, k.soft, {pad, (wh - line_h(label_font)) / 2 - 1, dw + 2, line_h(label_font)}, day,
               LV_TEXT_ALIGN_LEFT);
    saver_text(o, label_font, k.accent,
               {pad + dw + space, (wh - line_h(label_font)) / 2 - 1, nw + 2, line_h(label_font)}, number,
               LV_TEXT_ALIGN_LEFT);
  }
  if (!now.is_valid()) return;
  lv_obj_t *layer = nullptr;
  auto &hp = painter(stage, &layer);
  const int blade = std::max(5, (int) std::lround(R * 0.055f));
  const Hands h{cx,
                cy,
                R * 0.48f,
                R * 0.78f,
                R * 0.86f,
                R * 0.14f,
                blade,
                std::max(3, blade / 3),
                std::max(2, (int) std::lround(R * 0.011f)),
                k.hand,
                k.edge,
                k.accent,
                k.face,
                k.hands_rimmed,
                f.seconds && !screen_motion::still(),
                f.minute_hand};
  hands(hp, h, now);
  keep_hands(layer, hp, h, now);
}

// One line of the clock's row: its icon (if it has one) and its text, as the top bar shows the item.
struct Line {
  uint32_t icon;
  std::string text;
};

inline std::vector<Line> row_lines(const std::vector<header_bar::Item> &row, const std::string &degrees,
                                   const esphome::ESPTime &now) {
  std::vector<Line> out;
  if (!row.empty()) {
    for (const auto &item : row) {
      auto text = page_header::item_text(item, now, now_epoch(), screen_settings::current.clock_24h != 0);
      if (!text.empty() || item.icon) out.push_back({item.icon, text});
    }
  } else if (!degrees.empty()) {
    out.push_back({0, degrees});
  }
  return out;
}

// The day's block: its fonts and how many of the row's lines it takes, for a column w wide and h tall. `stacked`:
// beside the dial, every part under the one before; else (under the dial) the date as one row and the rest in a centred
// column.
struct Day {
  const lv_font_t *big = nullptr, *word = nullptr, *value = nullptr;
  int lines = 0, width = 0, height = 0;
};

// The lines' icons stand in one column, so every text starts at the same place whether its line has an icon or not.
inline bool with_icons(const std::vector<Line> &lines) {
  return header_icon_font && std::any_of(lines.begin(), lines.end(), [](const Line &l) { return l.icon != 0; });
}

inline int line_w(const Line &l, const lv_font_t *value, bool icons) {
  return (icons ? line_h(header_icon_font) + ui::mm(2) : 0) + text_width(l.text, value);
}

inline Day plan_day(const std::string &weekday, const std::string &month, const std::string &number,
                    const std::vector<Line> &lines, int w, int h, int dial_d, bool stacked) {
  Day d;
  const int g = ui::mm(2), gap = ui::mm(1);
  d.word = fitting({watch_value_font, watch_font, label_font}, {weekday, month}, stacked ? w : w / 2);
  std::vector<std::string> texts;
  for (const auto &l : lines) texts.push_back(l.text);
  d.value = fitting({watch_value_font, watch_font, label_font}, texts,
                    std::max(1, w - (header_icon_font ? line_h(header_icon_font) + ui::mm(2) : 0)));
  const int row_h = std::max(header_icon_font ? line_h(header_icon_font) : 0, line_h(d.value));
  const int words = line_h(d.word);
  for (d.lines = (int) lines.size(); d.lines >= 0; --d.lines) {
    const int rows = d.lines ? 2 * g + d.lines * row_h + (d.lines - 1) * gap : 0;
    const int room = std::min(h - (stacked ? 2 * words + 2 * g : 0) - rows, (int) (dial_d * 0.3f));
    const int side = stacked ? w : w - std::max(text_width(weekday, d.word), text_width(month, d.word)) - ui::mm(4);
    d.big = largest(number, side, room);
    if (digits_h(d.big) <= room) break;
  }
  d.lines = std::max(0, d.lines);
  const int dh = digits_h(d.big);
  int widest = stacked ? std::max({text_width(number, d.big), text_width(weekday, d.word), text_width(month, d.word)})
                       : text_width(number, d.big) + ui::mm(4) +
                             std::max(text_width(weekday, d.word), text_width(month, d.word));
  for (int i = 0; i < d.lines; ++i) widest = std::max(widest, line_w(lines[i], d.value, with_icons(lines)));
  d.width = std::min(w, widest);
  d.height = (stacked ? 2 * words + 2 * g + dh : std::max(dh, 2 * words)) +
             (d.lines ? 2 * g + d.lines * row_h + (d.lines - 1) * gap : 0);
  return d;
}

inline void draw_day(lv_obj_t *stage, const Ink &k, const Day &d, const std::string &weekday, const std::string &month,
                     const std::string &number, const std::vector<Line> &lines, int x, int y, bool stacked) {
  const int g = ui::mm(2), gap = ui::mm(1), words = line_h(d.word);
  int t, dh;
  digit_box(d.big, t, dh);
  int yy = y;
  if (stacked) {
    saver_text(stage, d.word, k.accent, {x, yy, d.width, words}, weekday, LV_TEXT_ALIGN_LEFT);
    yy += words + g;
    saver_text(stage, d.big, k.ink, {x, yy - t, text_width(number, d.big) + 2, line_h(d.big)}, number,
               LV_TEXT_ALIGN_LEFT);
    yy += dh + g;
    saver_text(stage, d.word, k.soft, {x, yy, d.width, words}, month, LV_TEXT_ALIGN_LEFT);
    yy += words;
  } else {
    // The day's number with the weekday over the month beside it, the pair on the digits' middle.
    const int nw = text_width(number, d.big), side = std::max(text_width(weekday, d.word), text_width(month, d.word));
    const int group = nw + ui::mm(4) + side, gx = x + (d.width - group) / 2, rh = std::max(dh, 2 * words);
    saver_text(stage, d.big, k.ink, {gx, yy + (rh - dh) / 2 - t, nw + 2, line_h(d.big)}, number, LV_TEXT_ALIGN_LEFT);
    saver_text(stage, d.word, k.accent, {gx + nw + ui::mm(4), yy + rh / 2 - words, side + 2, words}, weekday,
               LV_TEXT_ALIGN_LEFT);
    saver_text(stage, d.word, k.soft, {gx + nw + ui::mm(4), yy + rh / 2, side + 2, words}, month, LV_TEXT_ALIGN_LEFT);
    yy += rh;
  }
  if (!d.lines) return;
  yy += 2 * g;
  // Under the dial the lines stand in one centred column, left-aligned within it.
  int col = d.width;
  if (!stacked) {
    col = 0;
    for (int i = 0; i < d.lines; ++i) col = std::max(col, line_w(lines[i], d.value, with_icons(lines)));
  }
  const int lx = stacked ? x : x + (d.width - col) / 2;
  const int iw = header_icon_font ? line_h(header_icon_font) : 0, row_h = std::max(iw, line_h(d.value));
  for (int i = 0; i < d.lines; ++i) {
    const auto &l = lines[i];
    const int xx = lx + (with_icons(lines) ? iw + ui::mm(2) : 0);
    if (l.icon && header_icon_font)
      saver_text(stage, header_icon_font, k.soft, {lx, yy + (row_h - iw) / 2, iw + 2, iw}, tile_icon::utf8(l.icon),
                 LV_TEXT_ALIGN_LEFT);
    saver_text(stage, d.value, k.ink,
               {xx, yy + (row_h - line_h(d.value)) / 2, std::max(1, lx + d.width - xx), line_h(d.value)}, l.text,
               LV_TEXT_ALIGN_LEFT);
    yy += row_h + gap;
  }
}

inline void classic(lv_obj_t *stage, const SaverFace &f, const Ink &k, int W, int Hh, const esphome::ESPTime &now,
                    const std::vector<header_bar::Item> &row, const std::string &degrees) {
  const int S = std::min(W, Hh);
  const int m = std::max<int>(ui::mm(3), S * 0.05f);
  const bool side = W >= Hh * 1.3f, under = Hh >= W * 1.3f;
  const int D = S - 2 * m;
  if ((side || under) && now.is_valid() && now.month >= 1 && now.month <= 12) {
    const std::string weekday = weekday_text(now), month = tr(txt::date_months + now.month - 1),
                      number = std::to_string(now.day_of_month);
    const auto lines = row_lines(row, degrees, now);
    if (side) {
      // The dial and the day as one group in the middle of the glass.
      const int gap = std::max<int>(m, W * 0.05f), room = W - 2 * m - D - gap;
      const Day d = plan_day(weekday, month, number, lines, room, Hh - 2 * m, D, true);
      const int x0 = std::max(m, (W - (D + gap + d.width)) / 2);
      dial(stage, f, k, x0 + D / 2.f, Hh / 2.f, D / 2.f, false, now);
      draw_day(stage, k, d, weekday, month, number, lines, x0 + D + gap, (Hh - d.height) / 2, true);
    } else {
      const int gap = std::max<int>(m, Hh * 0.04f), room = Hh - 2 * m - D - gap;
      const Day d = plan_day(weekday, month, number, lines, W - 2 * m, room, D, false);
      const int y0 = std::max(m, (Hh - (D + gap + d.height)) / 2);
      dial(stage, f, k, W / 2.f, y0 + D / 2.f, D / 2.f, false, now);
      draw_day(stage, k, d, weekday, month, number, lines, (W - d.width) / 2, y0 + D + gap, false);
    }
    return;
  }
  dial(stage, f, k, W / 2.f, Hh / 2.f, D / 2.f, !side && !under, now);
}

// ---- Bauhaus: the glass as a grid of squares, each a shape in the school's colours, and a round clock with a ring.
// One square takes a new shape every minute, the whole glass a new composition every ten minutes, and the clock then
// moves to another spot near the middle, up to a twentieth of the short side away.
inline uint32_t mix32(uint32_t x) {
  x ^= x >> 16;
  x *= 0x7feb352du;
  x ^= x >> 15;
  x *= 0x846ca68bu;
  x ^= x >> 16;
  return x;
}

inline void bauhaus(lv_obj_t *stage, const SaverFace &f, const Ink &k, int W, int Hh, const esphome::ESPTime &now) {
  const bool dk = k.dark;
  // The school's colours, the clock's hands and marks and its dial, as the glass shows them (theme::bauhaus).
  const theme::BauhausTones tones = theme::bauhaus(dk);
  const uint32_t cream = tones.cream, black = tones.black, red = tones.red;
  const uint32_t colours[] = {red, tones.yellow, tones.blue, black, cream};
  const uint32_t hand = tones.hand, mark = tones.mark;
  const int S = std::min(W, Hh);
  lv_obj_set_style_bg_color(stage, theme::rgb(cream), 0);
  const int n = 3, cell = std::max(1, S / n);
  const int rows = std::max(n, (Hh + cell / 2) / cell), cols = std::max(n, (W + cell / 2) / cell), cells = rows * cols;
  const int hour = now.is_valid() ? now.hour : 0, minute = now.is_valid() ? now.minute : 0;
  const uint32_t period = (uint32_t) (now.is_valid() ? now.day_of_year : 0) * 144u + hour * 6 + minute / 10;
  // How often each square was drawn anew since this composition began, one square a minute.
  std::vector<uint8_t> turns(cells, 0);
  for (int m = 1; m <= minute % 10; ++m) ++turns[mix32(period * 977u + m) % cells];
  for (int r = 0; r < rows; ++r)
    for (int c = 0; c < cols; ++c) {
      uint32_t seed = mix32(period * 7919u + (r * cols + c) * 131u + turns[r * cols + c] * 31337u);
      auto next = [&]() {
        seed = mix32(seed + 0x9e3779b9u);
        return seed & 0x7FFF;
      };
      const int x = c * W / cols, y = r * Hh / rows, w = (c + 1) * W / cols - x, h = (r + 1) * Hh / rows - y,
                e = std::min(w, h);
      const uint32_t ground = colours[next() % 5];
      uint32_t fig = colours[next() % 5];
      if (fig == ground) fig = ground == cream ? black : cream;
      auto *square = kit::box(stage, {{x, y, w, h}, ground});
      switch (next() % 5) {
        case 0:
          kit::box(square, {{(w - e) / 2 + e / 8, (h - e) / 2 + e / 8, e * 3 / 4, e * 3 / 4}, fig, LV_RADIUS_CIRCLE});
          break;  // a circle
        case 1: {
          const int q = next() % 4;
          kit::box(square, {{q & 1 ? w - e : -e, q & 2 ? h - e : -e, 2 * e, 2 * e}, fig, LV_RADIUS_CIRCLE});
        } break;  // a quarter
        case 2: {
          const bool up = next() & 1;
          kit::box(square, {{(w - e) / 2, up ? -e / 2 : h - e / 2, e, e}, fig, LV_RADIUS_CIRCLE});
        } break;                                                   // a half
        case 3: kit::box(square, {{0, 0, w / 2, h}, fig}); break;  // half the square
        default:
          for (int i = 0; i < 3; ++i) kit::box(square, {{0, i * h / 3 + h / 12, w, std::max(2, h / 6)}, fig});
          break;  // stripes
      }
    }
  const float cx = W / 2.f, cy = Hh / 2.f, R = S * 0.36f;  // the clock in the middle; the squares change around it
  // A ring in the hands' colour keeps the clock its own object, also where a shape of its colour touches it.
  auto *face =
      kit::box(stage, {{(int) (cx - R), (int) (cy - R), (int) (2 * R), (int) (2 * R)}, tones.face, LV_RADIUS_CIRCLE});
  lv_obj_set_style_border_width(face, std::max(2, (int) (R * 0.035f)), 0);
  lv_obj_set_style_border_color(face, theme::rgb(hand), 0);
  auto &p = painter(stage);
  for (int i = 0; i < 12; ++i) {
    const float a = i * PI / 6;
    p.dot(cx + std::sin(a) * R * 0.84f, cy - std::cos(a) * R * 0.84f, i % 3 ? R * 0.025f : R * 0.05f,
          i % 3 ? hand : mark);
  }
  if (!now.is_valid()) return;
  lv_obj_t *layer = nullptr;
  auto &hp = painter(stage, &layer);
  const int w = std::max(6, (int) (R * 0.09f));
  hp.line(cx, cy, cx + std::sin(hour_angle(now)) * R * 0.48f, cy - std::cos(hour_angle(now)) * R * 0.48f, w, hand);
  if (f.minute_hand)
    hp.line(cx, cy, cx + std::sin(minute_angle(now)) * R * 0.72f, cy - std::cos(minute_angle(now)) * R * 0.72f,
            w * 2 / 3, hand);
  hp.dot(cx, cy, w * 0.75f, mark);
  const Hands h{cx,
                cy,
                0,
                0,
                R * 0.78f,
                0,
                w,
                0,
                std::max(2, w / 4),
                hand,
                hand,
                mark,
                mark,
                false,
                f.seconds && !screen_motion::still(),
                f.minute_hand};
  if (h.seconds) second_marks(hp, h, now.second);
  keep_hands(layer, hp, h, now);
}

// ======== The library: the faces a clock tile and the screensaver share (firmware 0.60.0+) ========
// Every face below draws into a room of any size: a clock tile's whole card (its padding and its rounded corners) or
// the whole glass of the screensaver (square corners). What a face draws follows that room's outline, the card's own
// corner included, the way Glass follows the glass. A face asks for nothing of where it stands: the caller gives the
// room, the tones and the time. tools/render/clock_study.py drew them first, on every board shape.

// The digit steps for a face: the tile's own step among them (FONT_TILE_SIZE), largest first.
inline std::vector<const lv_font_t *> face_steps() {
  std::vector<const lv_font_t *> out;
  for (auto *f : {bedside_font, display_font, tile_font, large_setpoint_font, setpoint_font, clock_font,
                  watch_value_font, watch_font})
    if (f && line_h(f) > 16 && std::find(out.begin(), out.end(), f) == out.end()) out.push_back(f);
  std::sort(out.begin(), out.end(), [](auto *a, auto *b) { return line_h(a) > line_h(b); });
  return out;
}

// Whether a font has every glyph of `s`: the setpoint's step has no colon, and a time in it showed a box (firmware
// preview, 2026-12-10).
inline bool draws(const lv_font_t *f, const std::string &s) {
  lv_font_glyph_dsc_t g;
  for (char c : s)
    if (c != ' ' && !lv_font_get_glyph_dsc(f, &g, (uint32_t) (unsigned char) c, 0)) return false;
  return true;
}

// The largest step that draws `s`, whose `s` fits w and whose digits are at most h tall; null when none does.
inline const lv_font_t *fit(const std::string &s, int w, int h) {
  for (auto *f : face_steps())
    if (draws(f, s) && text_width(s, f) <= w && digits_h(f) <= h) return f;
  return nullptr;
}

// The smallest step that draws `s`.
inline const lv_font_t *smallest_for(const std::string &s) {
  const auto all = face_steps();
  for (auto it = all.rbegin(); it != all.rend(); ++it)
    if (draws(*it, s)) return *it;
  return watch_font;
}

inline const lv_font_t *smallest_step() {
  const auto all = face_steps();
  return all.empty() ? watch_font : all.back();
}

inline lv_obj_t *words_at(lv_obj_t *p, const std::string &s, int x, int y, int w, const lv_font_t *f, uint32_t c,
                          lv_text_align_t align = LV_TEXT_ALIGN_LEFT) {
  return saver_text(p, f, c, {x, y, std::max(1, w), line_h(f)}, s, align);
}

// Digits with their visible top at y, from x, `w` wide.
inline lv_obj_t *digits_box(lv_obj_t *p, const std::string &s, int x, int y, int w, const lv_font_t *f, uint32_t c,
                            lv_text_align_t align = LV_TEXT_ALIGN_LEFT) {
  int t, h;
  digit_box(f, t, h);
  return saver_text(p, f, c, {x, y - t, std::max(1, w), line_h(f)}, s, align);
}

inline std::string two(int v) {
  char b[4];
  snprintf(b, sizeof(b), "%02d", v % 100);
  return b;
}

inline std::string hours_of(const esphome::ESPTime &t) {
  if (!t.is_valid()) return "--";
  if (screen_settings::current.clock_24h) return two(t.hour);
  return std::to_string(t.hour % 12 ? t.hour % 12 : 12);
}

inline std::string minutes_of(const esphome::ESPTime &t) { return t.is_valid() ? two(t.minute) : "--"; }
inline std::string time_of(const esphome::ESPTime &t) { return hours_of(t) + ":" + minutes_of(t); }
inline std::string day_line(const esphome::ESPTime &t) { return t.is_valid() ? date_text(t) : ""; }
// The day and the month alone ("10 december"), in the language's order.
inline std::string day_month(const esphome::ESPTime &t) {
  if (!t.is_valid() || t.month < 1 || t.month > 12) return "";
  return fill(fill(txt::date_day_month, "day", std::to_string(t.day_of_month)), "month",
              tr(txt::date_months + t.month - 1));
}

inline std::string day_short(const esphome::ESPTime &t) {
  if (!t.is_valid() || t.day_of_week < 1 || t.day_of_week > 7) return "";
  return std::string(tr(txt::date_weekdays_short + t.day_of_week - 1)) + " " + std::to_string(t.day_of_month);
}

// A point at `u` (0..1) along a rounded rectangle centred on (0, 0), clockwise from the top middle.
inline void outline_at(float u, float hx, float hy, float r, float &x, float &y) {
  const float sx = 2 * (hx - r), sy = 2 * (hy - r), arc = PI * r / 2, L = 2 * sx + 2 * sy + 4 * arc;
  float d = u * L;
  auto seg = [&](float len) {
    if (d <= len) return true;
    d -= len;
    return false;
  };
  if (seg(sx / 2)) {
    x = d;
    y = -hy;
    return;
  }
  if (seg(arc)) {
    const float a = d / std::max(1.f, r);
    x = hx - r + r * std::sin(a);
    y = -(hy - r) - r * std::cos(a);
    return;
  }
  if (seg(sy)) {
    x = hx;
    y = -(hy - r) + d;
    return;
  }
  if (seg(arc)) {
    const float a = d / std::max(1.f, r);
    x = hx - r + r * std::cos(a);
    y = (hy - r) + r * std::sin(a);
    return;
  }
  if (seg(sx)) {
    x = (hx - r) - d;
    y = hy;
    return;
  }
  if (seg(arc)) {
    const float a = d / std::max(1.f, r);
    x = -(hx - r) - r * std::sin(a);
    y = (hy - r) + r * std::cos(a);
    return;
  }
  if (seg(sy)) {
    x = -hx;
    y = (hy - r) - d;
    return;
  }
  if (seg(arc)) {
    const float a = d / std::max(1.f, r);
    x = -(hx - r) - r * std::cos(a);
    y = -(hy - r) - r * std::sin(a);
    return;
  }
  x = std::min(d, sx / 2) - sx / 2;
  y = -hy;
}

// A track along the room's outline, `inset` in from its edge: the part up to `done` (0..1) in `on`, the rest in `off`.
inline void track(Paint &p, const Room &room, float inset, float width, float done, uint32_t on, uint32_t off) {
  const float cx = room.W / 2.f, cy = room.H / 2.f, hx = cx - inset - width / 2, hy = cy - inset - width / 2;
  const float r = std::max(width, room.radius - inset - width / 2);
  if (hx <= r || hy <= r) return;
  const float L = 4 * (hx - r) + 4 * (hy - r) + 2 * PI * r;
  const int n = std::max(60, (int) (L / std::max(2, ui::px(3))));
  float px, py;
  outline_at(0, hx, hy, r, px, py);
  for (int i = 1; i <= n; ++i) {
    float x, y;
    const float u = i / (float) n;
    outline_at(u, hx, hy, r, x, y);
    p.line(cx + px, cy + py, cx + x, cy + y, (int) width, u <= done + 0.0001f ? on : off, true);
    px = x;
    py = y;
  }
}

inline float hour_frac(const esphome::ESPTime &t) { return t.is_valid() ? (t.hour % 12 + t.minute / 60.f) : 0; }
inline Hands plain_hands(const Tones &k, float cx, float cy, float hour, float minute, int blade) {
  return Hands{cx, cy,     hour,   minute,   minute,   0,     blade, std::max(2, blade / 3),
               1,  k.hand, k.edge, k.accent, k.ground, false, false, true};
}

// The room's outline, `m` in from its edge: its half sizes and corner.
struct Rim {
  float cx, cy, hx, hy, r;
};

inline Rim rim_of(const Room &room, float m) {
  return {room.W / 2.f, room.H / 2.f, room.W / 2.f - m, room.H / 2.f - m, std::max(0.f, room.radius - m * 0.8f)};
}

// ---- the seconds of a face of the library (catalogue/screen.yaml `clock: {seconds}`): what this draw asks for, and
// the layers that move on every second. A layer goes off the list as LVGL deletes it (a tile drawn again on the minute,
// a page turned away, the screensaver hidden), so the list holds what is on the glass and nothing else.
struct Drawing {
  bool seconds = false, saver = false;
};

inline Drawing drawing;
struct Ticker {
  lv_obj_t *layer;
  bool saver;
  int shown;
  std::function<void(int was, int second)> step;
};

inline std::vector<Ticker> tickers;
inline void ticker_gone(lv_event_t *e) {
  auto *o = static_cast<lv_obj_t *>(lv_event_get_target(e));
  tickers.erase(std::remove_if(tickers.begin(), tickers.end(), [o](const Ticker &k) { return k.layer == o; }),
                tickers.end());
}

inline void keep_ticking(lv_obj_t *layer, int second, std::function<void(int, int)> step) {
  tickers.push_back({layer, drawing.saver, second, std::move(step)});
  lv_obj_add_event_cb(layer, ticker_gone, LV_EVENT_DELETE, nullptr);
}

inline void tick_library(const esphome::ESPTime &t, bool saver) {
  if (!t.is_valid() || screen_motion::still()) return;
  for (auto &k : tickers) {
    if (k.saver != saver || k.shown == t.second || (!saver && !lv_obj_is_visible(k.layer))) continue;
    const int was = k.shown;
    k.shown = t.second;
    k.step(was, t.second);
  }
}

void tick_tiles(const esphome::ESPTime &t) { tick_library(t, false); }
// A seconds hand over a face's hands, in the accent: its marks last in the hands' layer, so only its strips are drawn
// again as it moves. `len` reaches as far as the minute hand or a little past it, `tail` behind the middle.
inline void seconds_hand(lv_obj_t *layer, Paint &p, Hands h, const esphome::ESPTime &now, float len, float tail) {
  h.second = len;
  h.tail = tail;
  h.seconds = true;
  h.sec = std::max(1, (int) std::lround(h.blade * 0.3f));
  second_marks(p, h, now.second);
  Paint *paint = &p;
  keep_ticking(layer, now.second, [layer, paint, h](int was, int second) { move_hand(layer, *paint, h, was, second); });
}

// A part of a layer drawn again: (x1, y1)-(x2, y2) in the layer's own coordinates.
inline void redraw_box(lv_obj_t *o, float x1, float y1, float x2, float y2) {
  lv_area_t coords;
  lv_obj_get_coords(o, &coords);
  lv_area_t box{coords.x1 + (int) std::floor(x1) - 2, coords.y1 + (int) std::floor(y1) - 2,
                coords.x1 + (int) std::ceil(x2) + 2, coords.y1 + (int) std::ceil(y2) + 2};
  lv_obj_invalidate_area(o, &box);
}

// ---- Rim (a tile's analog clock): the card is the dial. Ticks follow its rounded outline, the hands reach the ticks.
inline void face_rim(lv_obj_t *s, const Room &room, const Tones &k, const esphome::ESPTime &now) {
  const int S = std::min(room.W, room.H);
  const Rim o = rim_of(room, std::max<float>(ui::px(5), room.pad * 0.55f));
  const bool small = S < ui::mm(22);
  const float major = std::max<float>(ui::px(6), S * 0.085f), minor = std::max<float>(ui::px(3), S * 0.035f);
  const int wmaj = std::max(2, (int) std::lround(S * 0.016f)), wmin = std::max(1, (int) std::lround(S * 0.006f));
  const lv_font_t *nf = nullptr;
  for (auto *g : {watch_font, watch_value_font, control_font, label_font})
    if (g && digits_h(g) <= S * 0.11f) {
      nf = g;
      break;
    }
  const bool numerals = !small && nf;
  auto &p = painter(s);
  for (int i = 0; i < 60; ++i) {
    const bool hour = i % 5 == 0;
    if ((small && !hour) || (numerals && hour && (i / 5) % 3 == 0)) continue;
    const float a = i * PI / 30, dx = std::sin(a), dy = -std::cos(a), e = ring_edge(a, o.hx, o.hy, o.r),
                len = hour ? major : minor;
    p.line(o.cx + dx * e, o.cy + dy * e, o.cx + dx * (e - len), o.cy + dy * (e - len), hour ? wmaj : wmin,
           hour ? k.tick : k.minor, false);
  }
  if (numerals)
    for (int n = 3; n <= 12; n += 3) {
      const float a = n * PI / 6, dx = std::sin(a), dy = -std::cos(a), e = ring_edge(a, o.hx, o.hy, o.r);
      const std::string t = std::to_string(n);
      const float w = text_width(t, nf), h = digits_h(nf),
                  d = e - minor * 0.6f - (std::fabs(dx) * w / 2 + std::fabs(dy) * h / 2) - ui::px(2);
      digits_mid(s, t, (int) std::lround(o.cx + dx * d), (int) std::lround(o.cy + dy * d), nf, k.ink);
    }
  const float inner = std::min(o.hx, o.hy);
  if (!small && now.is_valid() && label_font) {
    const std::string d = day_short(now);
    const int pw = text_width(d, label_font) + ui::px(14), ph = line_h(label_font) + ui::px(4),
              y = (int) (o.cy + inner * 0.42f);
    if (y + ph < o.cy + inner - major) {
      auto *w = kit::box(s, {{(int) o.cx - pw / 2, y, pw, ph}, k.track, ph / 2});
      words_at(w, d, 0, ui::px(2), pw, label_font, k.soft, LV_TEXT_ALIGN_CENTER);
    }
  }
  if (!now.is_valid()) return;
  const int blade = std::max(ui::px(4), (int) std::lround(S * 0.038f));
  const float ah = hour_angle(now), am = minute_angle(now);
  lv_obj_t *layer = nullptr;
  auto &hp = painter(s, &layer);
  const Hands h = plain_hands(k, o.cx, o.cy, std::min(inner * 0.75f, (ring_edge(ah, o.hx, o.hy, o.r) - major) * 0.58f),
                              ring_edge(am, o.hx, o.hy, o.r) - major * (numerals ? 1.6f : 1.15f), blade);
  hands(hp, h, now);
  // The seconds hand reaches the inner ends of the ticks across the card's short side.
  if (drawing.seconds) seconds_hand(layer, hp, h, now, inner - major * 1.05f, inner * 0.16f);
}

// ---- Round (a tile's dial, Braun's calm): a round dial, the day beside it on a long room and under it on a tall one.
inline void face_round(lv_obj_t *s, const Room &room, const Tones &k, const esphome::ESPTime &now) {
  const int W = room.W - 2 * room.pad, H = room.H - 2 * room.pad, x0 = room.pad, y0 = room.pad;
  const bool side = W >= H * 1.35f, under = H >= W * 1.35f;
  int D = std::min(W, H);
  float cx = x0 + W / 2.f, cy = y0 + H / 2.f;
  if (now.is_valid() && side && label_font && control_font) {
    const std::string number = std::to_string(now.day_of_month), weekday = weekday_text(now),
                      month = std::string(tr(txt::date_months + now.month - 1));
    const lv_font_t *big = fit(number, W - D - ui::px(12), H * 45 / 100);
    if (big && W - D - ui::px(12) >= text_width(weekday, label_font)) {
      const int col =
          std::max({text_width(weekday, label_font), text_width(number, big), text_width(month, control_font)});
      const int gx = std::max(0, std::min(ui::px(24), (W - D - col) / 2)), left = x0 + (W - (D + gx + col)) / 2;
      cx = left + D / 2.f;
      const int h = line_h(label_font) + digits_h(big) + ui::px(12) + line_h(control_font), y = y0 + (H - h) / 2,
                x = left + D + gx;
      words_at(s, weekday, x, y, col + 2, label_font, k.accent);
      digits_box(s, number, x, y + line_h(label_font) + ui::px(4), col + 2, big, k.ink);
      words_at(s, month, x, y + line_h(label_font) + digits_h(big) + ui::px(10), col + 2, control_font, k.soft);
    }
  } else if (now.is_valid() && under && control_font) {
    const int dh = line_h(control_font) + ui::px(12);
    D = std::min(W, H - dh);
    cy = y0 + (H - dh) / 2.f;
    words_at(s, day_line(now), x0, (int) (cy + D / 2.f) + ui::px(10), W, control_font, k.soft, LV_TEXT_ALIGN_CENTER);
  }
  const float R = D / 2.f - 1;
  kit::box(s, {{(int) (cx - R), (int) (cy - R), (int) (2 * R), (int) (2 * R)}, k.track, LV_RADIUS_CIRCLE});
  auto &p = painter(s);
  const bool small = R < ui::mm(10);
  const lv_font_t *nf = nullptr;
  for (auto *g : {watch_font, watch_value_font, control_font, label_font})
    if (g && digits_h(g) <= R * 0.2f) {
      nf = g;
      break;
    }
  for (int i = 0; i < 60; ++i) {
    const bool hour = i % 5 == 0;
    if ((!hour && small) || (hour && !small && nf && (i / 5) % 3 == 0)) continue;
    const float a = i * PI / 30, dx = std::sin(a), dy = -std::cos(a), ro = R * 0.92f,
                len = hour ? R * 0.12f : R * 0.05f;
    p.line(cx + dx * ro, cy + dy * ro, cx + dx * (ro - len), cy + dy * (ro - len),
           hour ? std::max(2, (int) (R * 0.035f)) : std::max(1, (int) (R * 0.012f)), hour ? k.tick : k.minor, false);
  }
  if (!small && nf)
    for (int n = 3; n <= 12; n += 3) {
      const float a = n * PI / 6, dx = std::sin(a), dy = -std::cos(a);
      const std::string t = std::to_string(n);
      const float w = text_width(t, nf), h = digits_h(nf),
                  d = R * 0.92f - R * 0.12f - ui::px(3) - (std::fabs(dx) * w / 2 + std::fabs(dy) * h / 2);
      digits_mid(s, t, (int) (cx + dx * d), (int) (cy + dy * d), nf, k.ink);
    }
  if (!now.is_valid()) return;
  lv_obj_t *layer = nullptr;
  auto &hp = painter(s, &layer);
  const Hands h = plain_hands(k, cx, cy, R * 0.5f, R * 0.76f, std::max(ui::px(4), (int) (R * 0.075f)));
  hands(hp, h, now);
  if (drawing.seconds) seconds_hand(layer, hp, h, now, R * 0.86f, R * 0.16f);
}

// ---- Stack: the time as large as the room allows, the hours over the minutes on a room that is about as tall as wide.
// With its seconds, they stand small in the accent after the minutes, on the digits' foot.
// The step for the seconds beside digits of `g`: the largest whose digits are at most half as tall.
inline const lv_font_t *seconds_font(const lv_font_t *g) {
  const int most = digits_h(g) * 48 / 100;
  for (auto *f : face_steps())
    if (f != g && digits_h(f) <= most && draws(f, "00")) return f;
  for (auto *f : {control_font, label_font})
    if (f && digits_h(f) <= most) return f;
  return label_font ? label_font : watch_font;
}

inline void face_stack(lv_obj_t *s, const Room &room, const Tones &k, const esphome::ESPTime &now) {
  const int W = room.W - 2 * room.pad, H = room.H - 2 * room.pad, x0 = room.pad, y0 = room.pad;
  const std::string hh = hours_of(now), mm = minutes_of(now), line = time_of(now);
  const lv_font_t *df = label_font ? label_font : small_font;
  const int dl = line_h(df) + ui::px(4);
  const bool sec = drawing.seconds && now.is_valid();
  // What the seconds take after the digits: their gap and their width.
  auto beside = [&](const lv_font_t *g) {
    return sec ? std::max(ui::px(3), digits_h(g) / 8) + text_width("00", seconds_font(g)) + 2 : 0;
  };
  auto plan = [&](bool stacked, int top, const lv_font_t *&font, int &gap) {
    font = nullptr;
    gap = 0;
    for (auto *g : face_steps()) {
      const int dh = digits_h(g), gp = std::max(ui::px(2), dh / 7);
      if (!stacked && !draws(g, line)) continue;
      if ((stacked ? text_width("00", g) : text_width(line, g)) + beside(g) <= W &&
          (stacked ? 2 * dh + gp : dh) <= H - top) {
        font = g;
        gap = gp;
        return;
      }
    }
  };
  const lv_font_t *one, *two_rows;
  int g1, g2;
  plan(false, 0, one, g1);
  plan(true, 0, two_rows, g2);
  const bool stacked = two_rows && (!one || digits_h(two_rows) > digits_h(one) * 1.25f);
  const lv_font_t *font = stacked ? two_rows : one;
  int gap = stacked ? g2 : g1;
  if (!font) {
    font = smallest_for(stacked ? "00" : line);
    gap = 0;
  }
  // The day over it where that leaves the digits as large.
  const lv_font_t *with;
  int gw;
  plan(stacked, dl, with, gw);
  const bool date = now.is_valid() && with == font;
  const int dh = digits_h(font), block = stacked ? 2 * dh + gap : dh, top = date ? dl : 0,
            y = y0 + top + (H - top - block) / 2;
  if (date) {
    std::string d = day_line(now);
    if (text_width(d, df) > W) d = day_short(now);
    words_at(s, d, x0, y0, W, df, k.accent);
  }
  if (stacked) {
    digits_box(s, hh, x0, y, W, font, k.ink);
    digits_box(s, mm, x0, y + dh + gap, W, font, k.ink);
  } else {
    digits_box(s, line, x0, y, W, font, k.ink);
  }
  if (!sec) return;
  // The seconds beside the last row, their foot on the digits' foot: one label, its text changed every second.
  const lv_font_t *sf = seconds_font(font);
  const int last = stacked ? text_width(mm, font) : text_width(line, font), foot = y + block;
  const int sw = text_width("00", sf) + 2, sx = x0 + last + std::max(ui::px(3), dh / 8);
  auto *label = digits_box(s, two(now.second), sx, foot - digits_h(sf), sw, sf, k.accent);
  keep_ticking(label, now.second, [label](int, int second) { lv_label_set_text(label, two(second).c_str()); });
}

// ---- Corner (a tile's): a card like every other, the day where a card has its name, the time where it has its value.
inline void face_corner(lv_obj_t *s, const Room &room, const Tones &k, const esphome::ESPTime &now) {
  const int W = room.W - 2 * room.pad, H = room.H - 2 * room.pad, x0 = room.pad, y0 = room.pad;
  const std::string t = time_of(now);
  const bool huge = H >= ui::mm(55), big = H >= ui::mm(32);
  const lv_font_t *name = huge ? watch_font : label_font, *sub = huge  ? watch_value_font
                                                                 : big ? control_font
                                                                       : small_font;
  if (!name || !sub) return;
  const bool two = H >= line_h(name) + line_h(sub) + ui::px(16) + digits_h(smallest_step());
  const int head = line_h(name) + (two ? line_h(sub) : 0);
  const lv_font_t *font = fit(t, W, H - head - ui::px(8));
  if (!font || !now.is_valid()) {
    font = fit(t, W, H);
    if (!font) font = smallest_for(t);
    digits_box(s, t, x0, y0 + (H - digits_h(font)) / 2, W, font, k.ink);
    return;
  }
  const std::string weekday = weekday_text(now);
  words_at(s,
           text_width(weekday, name) <= W ? weekday : std::string(tr(txt::date_weekdays_short + now.day_of_week - 1)),
           x0, y0, W, name, k.accent);
  if (two) words_at(s, day_month(now), x0, y0 + line_h(name), W, sub, k.soft);
  digits_box(s, t, x0, y0 + H - digits_h(font), W, font, k.ink);
}

// ---- Ring: the hour so far as a track along the room's outline, the time and the day in its middle.
inline void face_ring(lv_obj_t *s, const Room &room, const Tones &k, const esphome::ESPTime &now) {
  const int S = std::min(room.W, room.H);
  const float tw = std::max<float>(ui::px(4), S * 0.03f), in = std::max<float>(ui::px(4), room.pad * 0.45f);
  const float done = now.is_valid() ? (now.minute + now.second / 60.f) / 60.f : 0;
  auto &p = painter(s);
  track(p, room, in, tw, done, k.accent, k.rail);
  const Rim o = rim_of(room, in + tw / 2);
  float ex, ey;
  outline_at(done, o.hx, o.hy, std::max(tw, room.radius - in - tw / 2), ex, ey);
  p.dot(o.cx + ex, o.cy + ey, tw * 0.9f, k.accent);
  p.dot(o.cx + ex, o.cy + ey, tw * 0.35f, k.ground);
  const int edge = std::max((int) (in + tw) + ui::px(6), room.pad), iw = room.W - 2 * edge, ih = room.H - 2 * edge;
  const std::string t = time_of(now);
  const lv_font_t *df = room.H >= ui::mm(40) ? watch_value_font : control_font;
  if (!df) df = label_font;
  const lv_font_t *font = fit(t, iw, ih - line_h(df) - ui::px(4));
  bool date = font && now.is_valid();
  if (!font) font = fit(t, iw, ih);
  if (!font) font = smallest_for(t);
  const int dh = digits_h(font), gap = ui::px(6), total = dh + (date ? gap + line_h(df) : 0), y = (room.H - total) / 2;
  digits_box(s, t, edge, y, iw, font, k.ink, LV_TEXT_ALIGN_CENTER);
  if (date) {
    std::string d = day_line(now);
    if (text_width(d, df) > iw) d = day_short(now);
    words_at(s, d, edge, y + dh + gap, iw, df, k.soft, LV_TEXT_ALIGN_CENTER);
  }
}

// A field from the middle to the room's edge, from angle a0 to a1 in steps, each running under the next so no seam of
// the ground shows between them. In a room with rounded corners (a tile's card) it ends on their curve, as the card
// does: drawn to beyond them, it stood out of the card onto the page (until firmware 0.78.0). A square room is filled
// to beyond its corners, which cut it.
inline void fan_field(Paint &p, const Room &room, float a0, float a1, int steps, uint32_t (*colour)(float),
                      uint32_t flat) {  // colour: null for one flat colour
  const float step = (a1 - a0) / steps, cx = room.W / 2.f, cy = room.H / 2.f, beyond = std::hypot(cx, cy) + 2;
  const auto edge = [&](float a) { return room.radius > 0 ? ring_edge(a, cx, cy, (float) room.radius) : beyond; };
  for (int i = 0; i < steps; ++i) {
    const float b0 = a0 + i * step, b1 = std::min(a1, b0 + 2 * step);
    const float r0 = edge(b0), r1 = edge(b1);
    p.tri(cx, cy, cx + std::sin(b0) * r0, cy - std::cos(b0) * r0, cx + std::sin(b1) * r1, cy - std::cos(b1) * r1,
          colour ? colour(i / (float) std::max(1, steps - 1)) : flat);
  }
}

// ---- Fan (Apple's Palette): the hour so far as a soft field that sweeps from 12 to the minute hand, to the corners.
inline void face_fan(lv_obj_t *s, const Room &room, const Tones &k, const esphome::ESPTime &now) {
  const int S = std::min(room.W, room.H);
  const float cx = room.W / 2.f, cy = room.H / 2.f;
  const Rim o = rim_of(room, std::max<float>(ui::px(5), room.pad * 0.55f));
  auto &p = painter(s);
  if (now.is_valid() && now.minute > 0) {
    const float end = minute_angle(now);
    fan_field(p, room, 0, end, std::max(2, (int) (end / (PI / 90))), nullptr,
              theme::wash(k.accent, k.ground, k.dark ? 70 : 48));
  }
  for (int i = 0; i < 12; ++i) {
    const float a = i * PI / 6, e = ring_edge(a, o.hx, o.hy, o.r), len = std::max<float>(ui::px(5), S * 0.05f);
    p.line(cx + std::sin(a) * e, cy - std::cos(a) * e, cx + std::sin(a) * (e - len), cy - std::cos(a) * (e - len),
           std::max(2, (int) (S * 0.014f)), i % 3 ? k.minor : k.tick, false);
  }
  if (!now.is_valid()) return;
  const float inner = std::min(o.hx, o.hy), ah = hour_angle(now), am = minute_angle(now);
  lv_obj_t *layer = nullptr;
  auto &hp = painter(s, &layer);
  const Hands h =
      plain_hands(k, cx, cy, std::min(inner * 0.7f, ring_edge(ah, o.hx, o.hy, o.r) * 0.55f),
                  ring_edge(am, o.hx, o.hy, o.r) - ui::px(4), std::max(ui::px(4), (int) std::lround(S * 0.04f)));
  hands(hp, h, now);
  if (drawing.seconds) seconds_hand(layer, hp, h, now, inner - ui::px(4), inner * 0.16f);
}

// Minutes of the day of "HH:MM", -1 when it is none.
inline int day_minutes(const std::string &hhmm) {
  if (hhmm.size() < 4) return -1;
  const auto colon = hhmm.find(':');
  if (colon == std::string::npos) return -1;
  return atoi(hhmm.substr(0, colon).c_str()) * 60 + atoi(hhmm.substr(colon + 1).c_str());
}

// ---- Sun (Apple's Solar Dial): the room's outline is the whole day, noon at the top and midnight at the bottom; its
// light part is the day (Home Assistant's sun), a sun stands at the hour; the time and the sunset in the middle.
inline void face_sun(lv_obj_t *s, const Room &room, const Tones &k, const esphome::ESPTime &now, const SunTimes &day) {
  const int S = std::min(room.W, room.H);
  const float tw = std::max<float>(ui::px(5), S * 0.045f), in = std::max<float>(ui::px(4), room.pad * 0.45f);
  const Rim o = rim_of(room, in + tw / 2);
  const float r = std::max(tw, room.radius - in - tw / 2);
  auto at = [](float minutes) {
    float u = (minutes / 60.f - 12) / 24.f;
    return u - std::floor(u);
  };
  const int rise = day_minutes(day.rise), set = day_minutes(day.set);
  const uint32_t sun = theme::foreground(theme::ha::AMBER), light = theme::soft(sun, k.ground, 120);
  auto &p = painter(s);
  const float L = 4 * (o.hx - r) + 4 * (o.hy - r) + 2 * PI * r;
  const int n = std::max(90, (int) (L / std::max(2, ui::px(3))));
  const float ur = rise >= 0 ? at(rise) : 0, us = set >= 0 ? at(set) : 0;
  float px, py;
  outline_at(0, o.hx, o.hy, r, px, py);
  for (int i = 1; i <= n; ++i) {
    float x, y;
    const float u = i / (float) n;
    outline_at(u, o.hx, o.hy, r, x, y);
    const bool lit = rise >= 0 && set >= 0 && (u >= ur || u <= us);
    p.line(o.cx + px, o.cy + py, o.cx + x, o.cy + y, lit ? (int) tw : std::max(2, (int) (tw * 0.45f)),
           lit ? light : k.rail, true);
    px = x;
    py = y;
  }
  if (now.is_valid()) {
    float sx, sy;
    outline_at(at(now.hour * 60 + now.minute), o.hx, o.hy, r, sx, sy);
    p.dot(o.cx + sx, o.cy + sy, tw * 1.05f, k.ground);
    p.dot(o.cx + sx, o.cy + sy, tw * 0.8f, sun);
  }
  const int edge = std::max((int) (in + tw) + ui::px(8), room.pad), iw = room.W - 2 * edge, ih = room.H - 2 * edge;
  const std::string t = time_of(now);
  const lv_font_t *df = room.H >= ui::mm(40) ? watch_value_font : control_font;
  if (!df) df = label_font;
  std::string line;
  if (set >= 0)
    line = fill(txt::sun_set, "time", screen_text::clock_text(day.set, screen_settings::current.clock_24h != 0, true));
  const lv_font_t *font = fit(t, iw, ih - (line.empty() ? 0 : line_h(df) + ui::px(4)));
  bool with = font && !line.empty();
  if (!font) font = fit(t, iw, ih);
  if (!font) font = smallest_for(t);
  const int dh = digits_h(font), gap = ui::px(6), total = dh + (with ? gap + line_h(df) : 0), y = (room.H - total) / 2;
  digits_box(s, t, edge, y, iw, font, k.ink, LV_TEXT_ALIGN_CENTER);
  if (with)
    words_at(s, text_width(line, df) <= iw ? line : day.set, edge, y + dh + gap, iw, df, k.soft, LV_TEXT_ALIGN_CENTER);
}

// ---- Dots (Nothing's dot matrix): the time in a grid of dots over the whole room, any size without a font; the dots
// that are not lit stay faintly there, so the room is a display.
inline const char *glyph5x7(char ch) {
  static const char *const G[] = {"01110100011000110001100011000101110", "00100011000010000100001000010001110",
                                  "01110100010000100010001000100011111", "11111000100010000010000011000101110",
                                  "00010001100101010010111110001000010", "11111100001111000001000011000101110",
                                  "00110010001000011110100011000101110", "11111000010001000100010000100001000",
                                  "01110100011000101110100011000101110", "01110100011000101111000010001001100"};
  return ch >= '0' && ch <= '9' ? G[ch - '0'] : nullptr;
}

inline void face_dots(lv_obj_t *s, const Room &room, const Tones &k, const esphome::ESPTime &now) {
  const int W = room.W - 2 * room.pad, H = room.H - 2 * room.pad;
  const std::string hh =
      now.is_valid() ? two(screen_settings::current.clock_24h ? now.hour : (now.hour % 12 ? now.hour % 12 : 12)) : "88";
  const std::string mm = minutes_of(now);
  // A cell of air round the digits: across, four digits of five, a colon and its gaps; stacked, two over two.
  const float c1 = std::min(W / 28.f, H / 9.f), c2 = std::min(W / 13.f, H / 17.f);
  const bool stack = c2 > c1 * 1.15f;
  const float cell = stack ? c2 : c1;
  const int gc = std::max(1, (int) (W / cell)), gr = std::max(1, (int) (H / cell));
  const float ox = room.pad + (W - gc * cell) / 2, oy = room.pad + (H - gr * cell) / 2, rad = cell * 0.36f;
  std::vector<uint8_t> lit(gc * gr, 0);
  auto put = [&](char ch, int x0, int y0) {
    const char *g = glyph5x7(ch);
    const int w = ch == ':' ? 1 : 5;
    for (int y = 0; y < 7; ++y)
      for (int x = 0; x < w; ++x) {
        const bool v = ch == ':' ? (y == 2 || y == 4) : (g && g[y * 5 + x] == '1');
        const int gx = x0 + x, gy = y0 + y;
        if (v && gx >= 0 && gy >= 0 && gx < gc && gy < gr) lit[gy * gc + gx] = 1;
      }
  };
  const int w = stack ? 11 : 25, h = stack ? 15 : 7, x0 = (gc - w) / 2, y0 = (gr - h) / 2;
  if (now.is_valid()) {
    if (stack) {
      put(hh[0], x0, y0);
      put(hh[1], x0 + 6, y0);
      put(mm[0], x0, y0 + 8);
      put(mm[1], x0 + 6, y0 + 8);
    } else {
      put(hh[0], x0, y0);
      put(hh[1], x0 + 6, y0);
      put(':', x0 + 12, y0);
      put(mm[0], x0 + 14, y0);
      put(mm[1], x0 + 20, y0);
    }
  }
  auto &p = painter(s);
  const uint32_t off = theme::unlit(k.ink, k.ground, k.dark ? 28 : 18);
  p.marks.reserve(size_t(gc) * gr);  // once, not grown by doubling
  for (int y = 0; y < gr; ++y)
    for (int x = 0; x < gc; ++x) {
      const bool on = lit[y * gc + x];
      p.dot(ox + x * cell + cell / 2, oy + y * cell + cell / 2, on ? rad * 1.15f : rad * 0.55f, on ? k.ink : off);
    }
}

// ---- Words (a word clock): the room is a grid of letters, the time lit in words to the five minutes, the rest faint.
// The grid fills the room, a square one (a square glass, a square card) to its edges, a long one as far as a cell stays
// within a third of square, in the middle; its letters are the largest text step a cell takes. Nothing else is on it
// (firmware 0.74.0 showed the minutes past the five as dots in its corners). Dutch on a Dutch screen, English on every
// other; a room too small for the grid shows the words alone.
struct WordGrid {
  const char *const *rows;
  int cols, count;
};

inline WordGrid word_grid() {
  static const char *const NL[] = {"HETKISAVIJF", "TIENATZVOOR", "OVERMEKWART", "HALFSPMOVER", "VOORTHGEENS",
                                   "TWEEPVCDRIE", "VIERVIJFZES", "ZEVENONEGEN", "ACHTTIENELF", "TWAALFBFUUR"};
  static const char *const EN[] = {"ITLISASAMPM", "ACQUARTERDC", "TWENTYFIVEX", "HALFSTENFTO", "PASTERUNINE",
                                   "ONESIXTHREE", "FOURFIVETWO", "EIGHTELEVEN", "SEVENTWELVE", "TENSEOCLOCK"};
  return strcmp(screen_text::LANGUAGE, "nl") == 0 ? WordGrid{NL, 11, 10} : WordGrid{EN, 11, 10};
}

struct Lit {
  int row, from, to;
};

// The words lit for a time, rounded down to five minutes.
inline std::vector<Lit> lit_words(const esphome::ESPTime &t, bool dutch, std::string &spoken) {
  std::vector<Lit> on;
  const int five = t.minute / 5;
  if (dutch) {
    static const Lit HOURS[] = {{9, 0, 5},  {4, 7, 9}, {5, 0, 3}, {5, 7, 10}, {6, 0, 3}, {6, 4, 7},
                                {6, 8, 10}, {7, 0, 4}, {8, 0, 3}, {7, 6, 10}, {8, 4, 7}, {8, 8, 10}};
    static const char *const HOUR_WORDS[] = {"twaalf", "een",   "twee", "drie",  "vier", "vijf",
                                             "zes",    "zeven", "acht", "negen", "tien", "elf"};
    on = {{0, 0, 2}, {0, 4, 5}};
    // Dutch counts toward the half from twenty past: "tien voor half drie".
    const int next = (t.hour + (five >= 4 ? 1 : 0)) % 12;
    static const char *const LEAD[] = {
        "",     "vijf over",      "tien over",      "kwart over", "tien voor half", "vijf voor half",
        "half", "vijf over half", "tien over half", "kwart voor", "tien voor",      "vijf voor"};
    switch (five) {
      case 1:
        on.push_back({0, 7, 10});
        on.push_back({2, 0, 3});
        break;
      case 2:
        on.push_back({1, 0, 3});
        on.push_back({2, 0, 3});
        break;
      case 3:
        on.push_back({2, 6, 10});
        on.push_back({3, 7, 10});
        break;
      case 4:
        on.push_back({1, 0, 3});
        on.push_back({1, 7, 10});
        on.push_back({3, 0, 3});
        break;
      case 5:
        on.push_back({0, 7, 10});
        on.push_back({1, 7, 10});
        on.push_back({3, 0, 3});
        break;
      case 6: on.push_back({3, 0, 3}); break;
      case 7:
        on.push_back({0, 7, 10});
        on.push_back({3, 7, 10});
        on.push_back({3, 0, 3});
        break;
      case 8:
        on.push_back({1, 0, 3});
        on.push_back({3, 7, 10});
        on.push_back({3, 0, 3});
        break;
      case 9:
        on.push_back({2, 6, 10});
        on.push_back({4, 0, 3});
        break;
      case 10:
        on.push_back({1, 0, 3});
        on.push_back({4, 0, 3});
        break;
      case 11:
        on.push_back({0, 7, 10});
        on.push_back({4, 0, 3});
        break;
      default: on.push_back({9, 8, 10}); break;
    }
    on.push_back(HOURS[next]);
    spoken = std::string(LEAD[five]) + (five ? " " : "") + HOUR_WORDS[next] + (five ? "" : " uur");
    return on;
  }
  static const Lit HOURS[] = {{8, 5, 10}, {5, 0, 2}, {6, 8, 10}, {5, 6, 10}, {6, 0, 3}, {6, 4, 7},
                              {5, 3, 5},  {8, 0, 4}, {7, 0, 4},  {4, 7, 10}, {9, 0, 2}, {7, 5, 10}};
  static const char *const HOUR_WORDS[] = {"twelve", "one",   "two",   "three", "four", "five",
                                           "six",    "seven", "eight", "nine",  "ten",  "eleven"};
  static const char *const LEAD[] = {
      "",          "five past",      "ten past",  "quarter past", "twenty past", "twenty-five past",
      "half past", "twenty-five to", "twenty to", "quarter to",   "ten to",      "five to"};
  on = {{0, 0, 1}, {0, 3, 4}};
  const int next = (t.hour + (five >= 7 ? 1 : 0)) % 12;
  const bool past = five >= 1 && five <= 6;
  switch (five) {
    case 1:
    case 11: on.push_back({2, 6, 9}); break;
    case 2:
    case 10: on.push_back({3, 5, 7}); break;
    case 3:
    case 9:
      on.push_back({1, 0, 0});
      on.push_back({1, 2, 8});
      break;
    case 4:
    case 8: on.push_back({2, 0, 5}); break;
    case 5:
    case 7:
      on.push_back({2, 0, 5});
      on.push_back({2, 6, 9});
      break;
    case 6: on.push_back({3, 0, 3}); break;
    default: on.push_back({9, 5, 10}); break;
  }
  if (five) on.push_back(past ? Lit{4, 0, 3} : Lit{3, 9, 10});
  on.push_back(HOURS[next]);
  spoken = std::string(LEAD[five]) + (five ? " " : "") + HOUR_WORDS[next] + (five ? "" : " o'clock");
  return on;
}

inline void face_words(lv_obj_t *s, const Room &room, const Tones &k, const esphome::ESPTime &now) {
  if (!now.is_valid()) return;
  const int W = room.W - 2 * room.pad, H = room.H - 2 * room.pad, x0 = room.pad, y0 = room.pad;
  const WordGrid grid = word_grid();
  const bool dutch = grid.rows[0][0] == 'H';
  std::string spoken;
  const auto on = lit_words(now, dutch, spoken);
  float cw = (float) W / grid.cols, ch = (float) H / grid.count;
  cw = std::min(cw, ch * 4 / 3.f);
  ch = std::min(ch, cw * 4 / 3.f);
  const lv_font_t *lf = nullptr;
  for (auto *g : {large_title_font, watch_value_font, watch_font, control_font, label_font})
    if (g && text_width("W", g) <= cw * 0.92f && digits_h(g) <= ch * 0.8f) {
      lf = g;
      break;
    }
  const uint32_t off = theme::unlit(k.ink, k.ground, k.dark ? 45 : 32);
  if (!lf) {
    // Too small for the grid: the words alone, as large as the room takes them, on two lines.
    const auto cut = spoken.rfind(' ');
    const std::string a = cut == std::string::npos ? spoken : spoken.substr(0, cut),
                      b = cut == std::string::npos ? "" : spoken.substr(cut + 1);
    const lv_font_t *pf = nullptr;
    for (auto *g : {watch_font, watch_value_font, control_font, label_font})
      if (g && text_width(a, g) <= W && 2 * line_h(g) <= H) {
        pf = g;
        break;
      }
    if (!pf) pf = label_font;
    const int y = y0 + (H - 2 * line_h(pf)) / 2;
    words_at(s, a, x0, y, W, pf, k.soft);
    words_at(s, b, x0, y + line_h(pf), W, pf, k.ink);
    return;
  }
  const float gx = x0 + (W - grid.cols * cw) / 2, gy = y0 + (H - grid.count * ch) / 2;
  for (int r = 0; r < grid.count; ++r)
    for (int i = 0; i < grid.cols; ++i) {
      bool lit = false;
      for (const auto &l : on) lit = lit || (l.row == r && i >= l.from && i <= l.to);
      const char letter[2] = {grid.rows[r][i], 0};
      words_at(s, letter, (int) (gx + i * cw), (int) (gy + r * ch + (ch - line_h(lf)) / 2), (int) cw, lf,
               lit ? k.ink : off, LV_TEXT_ALIGN_CENTER);
    }
}

// ---- LCD (Casio's F-91W): seven-segment digits and the faint segments they leave unlit, the seconds small, the day.
inline void seven(Paint &p, char ch, float x, float y, float w, float h, float t, uint32_t on, uint32_t off) {
  static const uint8_t M[] = {0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f};
  const uint8_t m = ch >= '0' && ch <= '9' ? M[ch - '0'] : 0;
  const float g = t * 0.25f, hh = h / 2;
  const float sg[7][4] = {{x + t / 2 + g, y + t / 2, x + w - t / 2 - g, y + t / 2},
                          {x + w - t / 2, y + t / 2 + g, x + w - t / 2, y + hh - g},
                          {x + w - t / 2, y + hh + g, x + w - t / 2, y + h - t / 2 - g},
                          {x + t / 2 + g, y + h - t / 2, x + w - t / 2 - g, y + h - t / 2},
                          {x + t / 2, y + hh + g, x + t / 2, y + h - t / 2 - g},
                          {x + t / 2, y + t / 2 + g, x + t / 2, y + hh - g},
                          {x + t / 2 + g, y + hh, x + w - t / 2 - g, y + hh}};
  for (int i = 0; i < 7; ++i) p.line(sg[i][0], sg[i][1], sg[i][2], sg[i][3], (int) t, (m >> i) & 1 ? on : off, false);
}

inline void face_lcd(lv_obj_t *s, const Room &room, const Tones &k, const esphome::ESPTime &now) {
  lv_obj_set_style_bg_color(s, theme::color(theme::CLOCK_LCD), 0);
  lv_obj_set_style_bg_opa(s, LV_OPA_COVER, 0);
  const uint32_t on = theme::hex(theme::CLOCK_LCD_INK), off = theme::hex(theme::CLOCK_LCD_GHOST);
  const std::string t = time_of(now);
  const std::string digits = (t.size() == 4 ? " " : "") + t;  // "9:41" keeps the place of the tens of hours
  const float pad = std::max<float>(room.pad, std::min(room.W, room.H) * 0.08f);
  const bool top = room.H >= ui::mm(16) && label_font;
  const float head = top ? line_h(label_font) + ui::px(4) : 0;
  // With its seconds (the option, on a glass that moves), they stand small after the minutes on the digits' foot, as
  // on the F-91W, in a layer of their own whose box alone is drawn again every second.
  const bool sec = drawing.seconds && now.is_valid();
  constexpr float SMALL = 0.55f;
  const float wide = 4 * 1.18f + 0.5f + (sec ? 0.2f + 2 * 1.18f * SMALL : 0);
  const float unit = (room.W - 2 * pad) / wide;
  const float dh = std::min(unit * 1.75f, room.H - 2 * pad - head), dw = dh / 1.75f, th = std::max(2.f, dw * 0.16f);
  float x = (room.W - wide * dw) / 2;
  const float y = pad + head + (room.H - 2 * pad - head - dh) / 2;
  auto &p = painter(s);
  for (char ch : digits) {
    if (ch == ':') {
      p.dot(x + dw * 0.2f, y + dh * 0.3f, th * 0.55f, on);
      p.dot(x + dw * 0.2f, y + dh * 0.7f, th * 0.55f, on);
      x += dw * 0.5f;
      continue;
    }
    seven(p, ch, x, y, dw, dh, th, on, off);
    x += dw * 1.18f;
  }
  if (sec) {
    const float sw = dw * SMALL, sh = dh * SMALL, st = std::max(2.f, th * SMALL), sx = x + dw * 0.2f, sy = y + dh - sh;
    lv_obj_t *layer = nullptr;
    auto &sp = painter(s, &layer);
    Paint *paint = &sp;
    auto draw = [=](int second) {
      paint->marks.clear();
      const std::string t = two(second);
      seven(*paint, t[0], sx, sy, sw, sh, st, on, off);
      seven(*paint, t[1], sx + sw * 1.18f, sy, sw, sh, st, on, off);
    };
    draw(now.second);
    keep_ticking(layer, now.second, [layer, draw, sx, sy, sw, sh](int, int second) {
      draw(second);
      redraw_box(layer, sx, sy, sx + sw * 2.2f, sy + sh);
    });
  }
  if (top && now.is_valid() && now.day_of_week >= 1) {
    const std::string day = tr(txt::date_weekdays_short + now.day_of_week - 1),
                      date = two(now.day_of_month) + "-" + two(now.month);
    words_at(s, day, (int) pad, (int) (pad * 0.7f), text_width(day, label_font) + 2, label_font, on);
    words_at(s, date, room.W - (int) pad - text_width(date, label_font) - 2, (int) (pad * 0.7f),
             text_width(date, label_font) + 2, label_font, on);
  }
}

// ---- Wander (Urwerk's wandering hour): the hour itself travels along a scale of the minutes; where it is, is the
// minute.
inline void face_wander(lv_obj_t *s, const Room &room, const Tones &k, const esphome::ESPTime &now) {
  if (!now.is_valid()) return;
  const int W = room.W, H = room.H;
  const bool tall = H > W * 0.9f;
  const float pad = std::max<float>(room.pad + ui::px(4), std::min(W, H) * 0.08f);
  const std::string h = hours_of(now);
  const float frac = now.minute / 60.f;
  const lv_font_t *sf = label_font;
  // Lying, the hour stands on the scale: it takes the height there is above it, inside the card's padding, so a low
  // card (one cell of the 4.3-inch) gets a smaller hour instead of one cut at its top.
  const float scale_y = H - pad - line_h(sf) - ui::px(6);
  const int room_above = (int) (scale_y - ui::px(14)) - room.pad;
  const lv_font_t *nf = fit("23", (int) (W * 0.35f), tall ? (int) (H * 0.3f) : std::min((int) (H * 0.5f), room_above));
  if (!nf) nf = smallest_step();
  auto &p = painter(s);
  if (!tall) {
    const float y = scale_y, x0 = pad, x1 = W - pad;
    p.line(x0, y, x1, y, std::max(2, ui::px(2)), k.tick, true);
    for (int m = 0; m <= 60; m += 5) {
      const float x = x0 + (x1 - x0) * m / 60.f;
      p.line(x, y, x, y - (m % 15 == 0 ? ui::px(10) : ui::px(5)), std::max(1, ui::px(2)), k.tick, false);
      if (m % 15 == 0) {
        const std::string t = std::to_string(m);
        const int w = text_width(t, sf);
        words_at(s, t, (int) (x - w / 2), (int) y + ui::px(6), w + 2, sf, k.soft, LV_TEXT_ALIGN_CENTER);
      }
    }
    const float x = x0 + (x1 - x0) * frac;
    p.line(x0, y, x, y, std::max(3, ui::px(4)), k.accent, true);
    p.tri(x, y - ui::px(4), x - ui::px(6), y - ui::px(12), x + ui::px(6), y - ui::px(12), k.accent);
    // The hour travels with the minute but keeps the card's padding at either end of the scale.
    const int w = text_width(h, nf), hx = std::max(room.pad, std::min(W - room.pad - w, (int) (x - w / 2)));
    digits_box(s, h, hx, (int) (y - ui::px(14) - digits_h(nf)), w + 2, nf, k.ink, LV_TEXT_ALIGN_CENTER);
    return;
  }
  // Standing: an arc of 120 degrees, the hour riding it, the minutes under it.
  const float cx = W / 2.f, cy = H * 0.72f, R = std::min(W / 2.f - pad, H * 0.6f);
  for (int i = 0; i <= 60; ++i) {
    const float a = (-60 + i * 2) * PI / 180, dx = std::sin(a), dy = -std::cos(a);
    p.line(cx + dx * R, cy + dy * R, cx + dx * R * (i % 15 == 0 ? 0.9f : 0.95f),
           cy + dy * R * (i % 15 == 0 ? 0.9f : 0.95f), i % 15 == 0 ? std::max(2, ui::px(2)) : 1,
           i <= now.minute ? k.accent : k.tick, false);
  }
  const float a = (-60 + frac * 120) * PI / 180;
  const int w = text_width(h, nf);
  digits_box(s, h, (int) (cx + std::sin(a) * R * 0.62f - w / 2),
             (int) (cy - std::cos(a) * R * 0.62f - digits_h(nf) / 2), w + 2, nf, k.ink, LV_TEXT_ALIGN_CENTER);
  if (watch_value_font)
    words_at(s, ":" + minutes_of(now), 0, (int) (cy + ui::px(4)), W, watch_value_font, k.soft, LV_TEXT_ALIGN_CENTER);
}

// ---- One dot (Movado's Museum dial): an empty room, one dot at 12, two slim hands.
inline void face_onedot(lv_obj_t *s, const Room &room, const Tones &k, const esphome::ESPTime &now) {
  const float cx = room.W / 2.f, cy = room.H / 2.f, R = std::min(room.W, room.H) / 2.f - room.pad;
  auto &p = painter(s);
  p.dot(cx, cy - R * 0.82f, R * 0.11f, theme::hex(theme::CLOCK_GOLD));
  if (!now.is_valid()) return;
  lv_obj_t *layer = nullptr;
  auto &hp = painter(s, &layer);
  auto hand = [&](float a, float l, float w) {
    hp.line(cx, cy, cx + std::sin(a) * l, cy - std::cos(a) * l, (int) w, k.ink, true);
  };
  hand(hour_angle(now), R * 0.5f, std::max(2.f, R * 0.035f));
  hand(minute_angle(now), R * 0.8f, std::max(2.f, R * 0.025f));
  hp.dot(cx, cy, std::max(2.f, R * 0.04f), k.ink);
  // Its seconds hand is a hair of the dot's gold, out to where the dot stands.
  if (drawing.seconds) {
    const int blade = std::max(4, (int) std::lround(R * 0.085f));
    const Hands h{cx,       cy,    0,    0,   0, 0, blade, 0, 1, k.ink, k.ink, theme::hex(theme::CLOCK_GOLD),
                  k.ground, false, true, true};
    seconds_hand(layer, hp, h, now, R * 0.82f, R * 0.14f);
  }
}

// ---- Pride: the Progress Pride flag (Daniel Quasar, 2018) behind the hands, over the whole room: its six stripes
// across, and at the hoist its chevron of black, brown, light blue, pink and white, every edge at 45 degrees, measured
// by the room's height as the flag is by its own (Wikimedia Commons, "LGBTQ+ rainbow flag Quasar Progress variant").
inline void face_pride(lv_obj_t *s, const Room &room, const Tones &k, const esphome::ESPTime &now) {
  const float W = room.W, H = room.H, S = std::min(W, H), cx = W / 2.f, cy = H / 2.f;
  static const theme::Role STRIPES[] = {theme::PRIDE_RED,   theme::PRIDE_ORANGE, theme::PRIDE_YELLOW,
                                        theme::PRIDE_GREEN, theme::PRIDE_BLUE,   theme::PRIDE_VIOLET};
  for (int i = 0; i < 6; ++i) {
    const int y0 = (int) std::lround(H * i / 6.f), y1 = (int) std::lround(H * (i + 1) / 6.f);
    kit::box(s, {{0, y0, (int) W, y1 - y0 + (i < 5 ? 1 : 0)}, theme::hex(STRIPES[i])});
  }
  // The chevron's bands as the flag paints them, the outer first: each a wedge from the hoist with its tip on the
  // middle line, `top` where its edges cross the hoist (above and below the room for the outer two) and `tip` how far
  // it reaches.
  struct Wedge {
    theme::Role role;
    float top, tip;
  };
  static const Wedge WEDGES[] = {{theme::PRIDE_BLACK, -0.2521f, 0.7517f},
                                 {theme::PRIDE_BROWN, -0.126f, 0.6257f},
                                 {theme::PRIDE_LIGHT_BLUE, 0.f, 0.5018f},
                                 {theme::PRIDE_PINK, 0.126f, 0.3727f},
                                 {theme::PRIDE_WHITE, 0.252f, 0.2496f}};
  auto &p = painter(s);
  for (const auto &w : WEDGES) p.tri(0, H * w.top, H * w.tip, cy, 0, H * (1 - w.top), theme::hex(w.role));
  if (!now.is_valid()) return;
  // The hands as a watch draws them, white over every colour of the flag: a thin stem out of the middle, then a
  // rounded blade, each with a soft shadow under it rather than an outline; the middle a white cap with a dark pin.
  const uint32_t white = theme::hex(theme::CLOCK_HAND), dark = theme::hex(theme::PRIDE_BLACK);
  const float r = S / 2.f - room.pad, off = std::max(1.f, S * 0.008f);
  const int blade = std::max(ui::px(4), (int) std::lround(S * 0.045f)), stem = std::max(2, blade / 3);
  lv_obj_t *pride_layer = nullptr;
  auto &hp = painter(s, &pride_layer);
  auto hand = [&](float a, float len, int w, bool shadow) {
    const float dx = std::sin(a), dy = -std::cos(a), from = std::max<float>(ui::px(5), len * 0.18f);
    if (shadow) {
      hp.shade(cx + dx * from + off, cy + dy * from + off * 1.5f, cx + dx * len + off, cy + dy * len + off * 1.5f,
               w + 2, dark, LV_OPA_30);
      return;
    }
    hp.line(cx, cy, cx + dx * from, cy + dy * from, stem, white);
    hp.line(cx + dx * from, cy + dy * from, cx + dx * len, cy + dy * len, w, white);
  };
  const float ah = hour_angle(now), am = minute_angle(now);
  hand(ah, r * 0.52f, blade, true);
  hand(am, r * 0.84f, blade * 3 / 4, true);
  hand(ah, r * 0.52f, blade, false);
  hand(am, r * 0.84f, blade * 3 / 4, false);
  hp.dot(cx, cy, blade * 0.7f, white);
  hp.dot(cx, cy, std::max(1.f, blade * 0.22f), dark);
  // A white seconds hand, slim, over the cap with its dark pin.
  if (drawing.seconds)
    seconds_hand(pride_layer, hp,
                 Hands{cx, cy, 0, 0, 0, 0, blade, stem, 1, white, white, white, dark, false, true, true}, now, r * 0.9f,
                 r * 0.15f);
}

Face face_of(const std::string &key) {
  static const char *const KEYS[] = {"analog", "dial",  "digital", "stack",  "corner", "ring", "fan",
                                     "sun",    "words", "lcd",     "wander", "onedot", "pride"};
  for (int i = 0; i < FACE_COUNT; ++i)
    if (key == KEYS[i]) return static_cast<Face>(i);
  // The screensaver names the dot matrix and the dial itself; on a tile they stand in the places of the digital clock
  // and the dial.
  if (key == "dots") return DIGITS;
  return NONE;
}

// The faces that can show their seconds, by their keys (catalogue/screen.yaml `clock: {seconds}`, generated).
bool has_seconds(Face face) {
  static const char *const KEYS[] = {"analog", "dial",  "digital", "stack",  "corner", "ring", "fan",
                                     "sun",    "words", "lcd",     "wander", "onedot", "pride"};
  if (face >= FACE_COUNT) return false;
  for (const char *key : tile_catalogue::CLOCK_SECONDS)
    if (strcmp(key, KEYS[face]) == 0) return true;
  return false;
}

void draw_face(lv_obj_t *stage, Face face, const Room &room, const Tones &k, const esphome::ESPTime &now,
               const SunTimes &day, bool seconds) {
  // Seconds only where the face has them and the glass moves; a still glass prints the minute.
  drawing.seconds = seconds && has_seconds(face) && !screen_motion::still();
  switch (face) {
    case RIM: face_rim(stage, room, k, now); break;
    case ROUND: face_round(stage, room, k, now); break;
    case DIGITS: face_dots(stage, room, k, now); break;
    case STACK: face_stack(stage, room, k, now); break;
    case CORNER: face_corner(stage, room, k, now); break;
    case RING: face_ring(stage, room, k, now); break;
    case FAN: face_fan(stage, room, k, now); break;
    case SUN: face_sun(stage, room, k, now, day); break;
    case WORDS: face_words(stage, room, k, now); break;
    case LCD: face_lcd(stage, room, k, now); break;
    case WANDER: face_wander(stage, room, k, now); break;
    case ONEDOT: face_onedot(stage, room, k, now); break;
    case PRIDE: face_pride(stage, room, k, now); break;
    default: break;
  }
  drawing = Drawing{};
}

// ---- the face on the glass: drawn whole into the screensaver's root, every minute
void draw(lv_obj_t *root, const SaverFace &f, const esphome::ESPTime &at, const std::vector<header_bar::Item> &row,
          const std::string &degrees) {
  forget();
  // The time the face is drawn for: this minute, or without its minute hand the step of ten minutes it stands for.
  const esphome::ESPTime now = stood(f, at);
  const int W = overlay_card::screen_width(), Hh = overlay_card::screen_height();
  const Ink k = ink(f);
  lv_obj_set_style_bg_color(root, theme::rgb(k.face), 0);
  auto *stage = kit::room(root, {0, 0, W, Hh});
  if (f.kind == SaverFace::BAUHAUS) lv_obj_set_style_bg_opa(stage, LV_OPA_COVER, 0);
  if (f.kind == SaverFace::LIBRARY) {
    // A face of the library over the whole glass, in the face's look; the glass has square corners.
    Tones t;
    t.ground = k.face;
    t.ink = k.ink;
    t.soft = k.soft;
    t.tick = k.tick;
    t.minor = k.minor;
    t.hand = k.ink;
    t.edge = k.edge;
    t.accent = k.accent;
    t.track = k.raised;
    t.rail = theme::rail(k.raised, k.face);
    t.dark = k.dark;
    const int S = std::min(W, Hh);
    drawing.saver = true;
    draw_face(stage, static_cast<Face>(f.library), Room{W, Hh, std::max<int>(ui::mm(3), S * 0.05f), 0}, t, now,
              SunTimes{f.rise, f.set}, f.seconds);
    return;
  }
  if (f.kind == SaverFace::GLASS) glass(stage, f, k, W, Hh, now);
  else if (f.kind == SaverFace::CLASSIC) classic(stage, f, k, W, Hh, now, row, degrees);
  else bauhaus(stage, f, k, W, Hh, now);
}

}  // namespace clock_faces
}  // namespace runtime_tiles
#endif
