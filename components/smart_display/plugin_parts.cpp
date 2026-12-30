// The parts a plugin draws its data with (plugin API 0.39, plugin_api.h "Drawing data"): a graph, bars, a ring, a
// level, a ruler, a number with its unit, an icon on its disc. Each is one LVGL object with its data beside it, painted
// in its own draw event from the theme, so a new look or another card colour needs nothing of the plugin.
//
// Apart from plugin_host.cpp because it knows nothing of a plugin's life: it is kit.h for data. A firmware without a
// plugin compiles none of it, and one whose plugins call none of it links none of it.
#define SD_GLOBALS_ELSEWHERE  // the globals of the headers are main.cpp's (sd_global.h)
#ifndef ESP_SCREEN_HOST       // the WASM preview has no ESPHome defines
#include "esphome/core/defines.h"
#endif
#ifdef USE_TESSERA_PLUGINS
#include "runtime_tiles.h"
#include "plugin_api.h"
#include "curve_mask.h"
#include "plugin_dress.h"
#include "meter_paint.h"

namespace rt = runtime_tiles;

namespace tessera::ui {
namespace {

constexpr lv_opa_t QUIET = 46;    // what a bar, a ring or a level has not reached, in its own hue
constexpr lv_opa_t RESTING = 92;  // a bar that is not the one it is about

// What each part keeps beside its object. Freed with the object.
struct Part : InPsram {
  enum Kind : uint8_t { GRAPH, BARS, RING, LEVEL, TAPE, BADGE, VALUE } kind;
  Hue hue;
  explicit Part(Kind k, Hue h) : kind(k), hue(h) {}
  virtual ~Part() = default;
  virtual void paint(lv_layer_t *, const lv_area_t &, lv_obj_t *) {}
};

uint32_t line_hex(Hue h) { return theme::hue(static_cast<size_t>(h)); }
lv_color_t colour(Hue h) { return lv_color_hex(line_hex(h)); }
// A tone of a hue that lies on the card whatever the card's colour is: the hue itself, thin. A glass of ink has no thin
// ink; there it is the paper's own soft tone.
struct Wash {
  lv_color_t color;
  lv_opa_t opa;
};

Wash wash(Hue h, lv_opa_t opa) {
  if (theme::shades()) return {colour(h), opa};
  return {theme::color(theme::GRID), LV_OPA_COVER};
}

void draw(lv_event_t *e) {
  auto *obj = static_cast<lv_obj_t *>(lv_event_get_current_target(e));
  theme::LookOf look(obj);
  lv_area_t at;
  lv_obj_get_coords(obj, &at);
  static_cast<Part *>(lv_event_get_user_data(e))->paint(lv_event_get_layer(e), at, obj);
}

void event(lv_event_t *e) {
  auto *part = static_cast<Part *>(lv_event_get_user_data(e));
  if (lv_event_get_code(e) == LV_EVENT_DELETE) {
    delete part;
    return;
  }
  // A number's object is as high as its digits; its labels are as high as their line, and a comma's tail hangs under
  // the digits' foot.
  if (part->kind == Part::VALUE) lv_event_set_ext_draw_size(e, lv_font_get_line_height(font(Font::VALUE)));
}

lv_obj_t *put(lv_obj_t *parent, Part *part) {
  auto *o = kit::room(parent);
  lv_obj_add_event_cb(o, draw, LV_EVENT_DRAW_MAIN, part);
  lv_obj_add_event_cb(o, event, LV_EVENT_DELETE, part);
  lv_obj_add_event_cb(o, event, LV_EVENT_REFR_EXT_DRAW_SIZE, part);
  return o;
}

// The part behind an object, or nullptr for an object that is none. It is asked of the part's own event, not of the
// object's user data, which is the plugin's to use.
Part *any_part(lv_obj_t *o) {
  if (!o) return nullptr;
  for (uint32_t i = 0; i < lv_obj_get_event_count(o); ++i) {
    auto *dsc = lv_obj_get_event_dsc(o, i);
    if (lv_event_dsc_get_cb(dsc) == event) return static_cast<Part *>(lv_event_dsc_get_user_data(dsc));
  }
  return nullptr;
}

// The same, for one kind of part.
template <class T>
T *part_of(lv_obj_t *o, Part::Kind kind) {
  auto *part = any_part(o);
  return part && part->kind == kind ? static_cast<T *>(part) : nullptr;
}

void rect(lv_layer_t *layer, float x1, float y1, float x2, float y2, lv_color_t color, lv_opa_t opa, int radius) {
  lv_draw_rect_dsc_t d;
  lv_draw_rect_dsc_init(&d);
  d.bg_color = color;
  d.bg_opa = opa;
  d.radius = radius;
  const lv_area_t a = {int32_t(std::lround(x1)), int32_t(std::lround(y1)), int32_t(std::lround(x2)) - 1,
                       int32_t(std::lround(y2)) - 1};
  if (a.x2 >= a.x1 && a.y2 >= a.y1) lv_draw_rect(layer, &d, &a);
}

void disc(lv_layer_t *layer, float cx, float cy, int size, lv_color_t color) {
  const float x = std::round(cx - size / 2.0f), y = std::round(cy - size / 2.0f);
  rect(layer, x, y, x + size, y + size, color, LV_OPA_COVER, LV_RADIUS_CIRCLE);
}

void arc(lv_layer_t *layer, float cx, float cy, int radius, int width, float from, float to, lv_color_t color,
         lv_opa_t opa) {
  lv_draw_arc_dsc_t d;
  lv_draw_arc_dsc_init(&d);
  d.color = color;
  d.opa = opa;
  d.width = width;
  d.rounded = to - from < 360;
  d.center = {int32_t(std::lround(cx)), int32_t(std::lround(cy))};
  d.radius = radius;
  d.start_angle = static_cast<lv_value_precise_t>(to - from >= 360 ? 0 : std::fmod(from, 360.0f));
  d.end_angle = static_cast<lv_value_precise_t>(to - from >= 360 ? 360 : std::fmod(to, 360.0f));
  lv_draw_arc(layer, &d);
}

lv_color_t ground(lv_obj_t *o) { return plugin_dress::ground(o); }

bool same(float a, float b) { return a == b || (std::isnan(a) && std::isnan(b)); }
template <class T>
bool same(const T *a, size_t n, const List<T> &b) {
  if (n != b.size()) return false;
  for (size_t i = 0; i < n; ++i)
    if constexpr (std::is_floating_point_v<T>) {
      if (!same(a[i], b[i])) return false;
    } else if (a[i] != b[i]) return false;
  return true;
}

// ---- A graph
struct GraphPart : Part {
  List<float> values;
  GraphLook look;
  float low = 0, high = 1;  // the scale it is drawn on
  List<curve_mask::Point> points;
  int w = 0, h = 0;  // the size the points and the mask were made for
  uint8_t *mask = nullptr;
  bool stale = true;
  lv_image_dsc_t image{};
  explicit GraphPart(Hue h) : Part(GRAPH, h) {}
  ~GraphPart() override { drop(); }
  void drop() {
    if (!mask) return;
    lv_image_cache_drop(&image);
    roomy::release(mask);
    mask = nullptr;
  }
  int stroke() const { return std::clamp(h * 4 / 100, ::ui::px(2) + 1, ::ui::px(4)); }
  float dot() const { return look.dot && w >= mm(12) ? stroke() * 1.55f : 0; }
  // The line starts on the left edge, under the words over it; at the right it leaves room for the dot and its ring.
  float x_of(float index) const {
    const float left = stroke() / 2.0f, right = std::max(left, dot() + stroke() * 0.8f);
    return left + index / std::max<size_t>(1, values.size() - 1) * (w - left - right);
  }
  float y_of(float value) const {
    const float top = dot() + stroke() * 0.8f, bottom = h - std::max(stroke() / 2.0f + 1, dot() + stroke() * 0.8f);
    return bottom - std::clamp((value - low) / std::max(1e-9f, high - low), 0.0f, 1.0f) * (bottom - top);
  }
  void place(int width, int height) {
    if (!stale && w == width && h == height) return;
    w = width;
    h = height;
    stale = true;
    points.clear();
    low = look.low;
    high = look.high;
    const auto spots = curve_mask::thinned(values, w, stroke());
    float least = INFINITY, most = -INFINITY;
    for (const auto &spot : spots) least = std::min(least, spot.value), most = std::max(most, spot.value);
    if (std::isfinite(look.line)) least = std::min(least, look.line), most = std::max(most, look.line);
    if (!std::isfinite(low)) low = least;
    if (!std::isfinite(high)) high = most;
    if (!(high - low > 1e-9f)) low -= 1, high += 1;  // a flat day runs through the middle
    for (const auto &spot : spots) points.push_back({x_of(spot.index), y_of(spot.value)});
  }
  void paint(lv_layer_t *layer, const lv_area_t &at, lv_obj_t *o) override {
    place(lv_area_get_width(&at), lv_area_get_height(&at));
    if (points.size() < 2 || w < 8 || h < 8) return;
    if (std::isfinite(look.line)) dotted(layer, at, y_of(look.line), o);
#ifdef SD_GRAPH_PICTURE
    if (rt::graph_as_picture() && by_mask(layer, at)) return;
#endif
    by_line(layer, at);
  }
  // A line of short dashes across the graph, a value to compare with.
  void dotted(lv_layer_t *layer, const lv_area_t &at, float y, lv_obj_t *obj) {
    const int thin = std::max(1, ::ui::px(1)), dash = ::ui::px(3), step = ::ui::px(7);
    for (int x = 0; x + dash <= w; x += step)
      rect(layer, at.x1 + x, at.y1 + y - thin / 2.0f, at.x1 + x + dash, at.y1 + y + thin / 2.0f,
           plugin_dress::worn(obj, theme::MUTED), theme::shades() ? 130 : LV_OPA_COVER, 0);
  }
  bool by_mask(lv_layer_t *layer, const lv_area_t &at) {
    if (stale) {
      drop();
      mask = static_cast<uint8_t *>(roomy::allocate(size_t(w) * h));
      if (!mask) return false;
      curve_mask::Shape s;
      s.stroke = float(stroke());
      s.area = look.area ? (theme::dark ? 0.42f : 0.30f) : 0;
      s.now_x = std::isfinite(look.now) ? x_of(look.now) : -1;
      s.dot = dot();
      s.gap = stroke() * 0.8f;
      curve_mask::draw(mask, w, h, points, s);
      image = {};
      image.header.magic = LV_IMAGE_HEADER_MAGIC;
      image.header.cf = LV_COLOR_FORMAT_A8;
      image.header.w = image.header.stride = w;
      image.header.h = h;
      image.data = mask;
      image.data_size = uint32_t(w) * h;
      stale = false;
    }
    lv_draw_image_dsc_t d;
    lv_draw_image_dsc_init(&d);
    d.src = &image;
    d.recolor = colour(hue);
    d.recolor_opa = LV_OPA_COVER;
    lv_draw_image(layer, &d, &at);
    return true;
  }
  // A board without the memory for a mask (the CYD) and a glass of ink: LVGL's own line over an even tone.
  void by_line(lv_layer_t *layer, const lv_area_t &at) {
    stale = false;
    const float until = std::isfinite(look.now) ? x_of(look.now) : float(w);
    const theme::Dress under = theme::area(line_hex(hue));
    std::vector<float> m;
    curve_mask::slopes(points, m);
    constexpr int STEP = 3;
    auto walk = [&](auto &&piece) {
      size_t stretch = 0;
      float px = points.front().x, py = points.front().y, y, slope;
      while (px < points.back().x) {
        const float x = std::min(px + STEP, points.back().x);
        curve_mask::at(points, m, stretch, x, y, slope);
        piece(at.x1 + px, at.y1 + py, at.x1 + x, at.y1 + y, x <= until);
        px = x;
        py = y;
      }
    };
    if (look.area)
      walk([&](float ax, float ay, float bx, float by, bool past) {
        if (past) theme::area_under(layer, lv_color_hex(under.ground), under.opa / 2, ax, ay, bx, by, at.y2 + 1);
      });
    lv_draw_line_dsc_t line;
    lv_draw_line_dsc_init(&line);
    line.color = colour(hue);
    line.width = stroke();
    line.round_start = line.round_end = 1;
    walk([&](float ax, float ay, float bx, float by, bool past) {
      line.opa = past ? LV_OPA_COVER : 97;
      line.p1 = {static_cast<lv_value_precise_t>(ax), static_cast<lv_value_precise_t>(ay)};
      line.p2 = {static_cast<lv_value_precise_t>(bx), static_cast<lv_value_precise_t>(by)};
      lv_draw_line(layer, &line);
    });
    if (dot() <= 0) return;
    size_t stretch = 0;
    float y, slope;
    const float x = std::clamp(until, points.front().x, points.back().x);
    curve_mask::at(points, m, stretch, x, y, slope);
    disc(layer, at.x1 + x, at.y1 + y, int(2 * dot()) | 1, colour(hue));
  }
};

// ---- Bars
struct BarsPart : Part {
  List<float> values, floors;
  List<Hue> hues;
  BarsLook look;
  explicit BarsPart(Hue h) : Part(BARS, h) {}
  void scale(float &low, float &high) const {
    low = look.low;
    high = look.high;
    float least = floors.empty() ? 0 : INFINITY, most = floors.empty() ? 0 : -INFINITY;
    for (const auto *list : {&values, &floors})
      for (float v : *list)
        if (std::isfinite(v)) least = std::min(least, v), most = std::max(most, v);
    if (!std::isfinite(low)) low = least;
    if (!std::isfinite(high)) high = most;
    if (!(high - low > 1e-9f)) high = low + 1;
  }
  // Where bar `i` stands, in the object's pixels.
  Span span(size_t i, int w) const {
    const float pitch = float(w) / values.size();
    const int gap = std::max(::ui::px(2), int(pitch * (values.size() > 16 ? 0.30f : 0.36f)));
    const int wide = std::clamp(int(pitch) - gap, 1, mm(5));
    // The first bar starts at the left edge and the last ends at the right, on one line with the words above them.
    const float free = values.size() > 1 ? float(w - wide) / (values.size() - 1) : 0;
    return {int(std::lround(i * free)), wide};
  }
  void paint(lv_layer_t *layer, const lv_area_t &at, lv_obj_t *o) override {
    const int w = lv_area_get_width(&at), h = lv_area_get_height(&at);
    if (values.empty() || w < 4 || h < 4) return;
    float low, high;
    scale(low, high);
    auto y_of = [&](float v) { return at.y2 + 1 - std::clamp((v - low) / (high - low), 0.0f, 1.0f) * h; };
    for (size_t i = 0; i < values.size(); ++i) {
      const Span s = span(i, w);
      const float x = at.x1 + s.x;
      const Hue own = i < hues.size() ? hues[i] : hue;
      const bool about = look.now < 0 || look.now == int(i) || own != hue;  // a hue of its own means something
      Wash tone = about ? Wash{colour(own), LV_OPA_COVER} : wash(own, RESTING);
      const int radius = std::min(s.width / 2, ::ui::px(6));
      if (!std::isfinite(values[i])) {
        // Nothing is known here: a dot on the ground line keeps the place.
        const int size = std::min(s.width, ::ui::px(4));
        rect(layer, x + (s.width - size) / 2, at.y2 + 1 - size, x + (s.width + size) / 2, at.y2 + 1,
             plugin_dress::worn(o, theme::MUTED), 90, LV_RADIUS_CIRCLE);
        continue;
      }
      float a = y_of(values[i]),
            b = y_of(i < floors.size() && std::isfinite(floors[i]) ? floors[i] : std::max(low, std::min(0.0f, high)));
      if (a > b) std::swap(a, b);
      // The least a bar is: as high as it is wide at its corners, so a small value is a small bar and never a crumb.
      const float least = std::min(float(s.width), 2.0f * radius);
      if (b - a < least) {
        if (b - least >= at.y1) a = b - least;
        else b = a + least;
      }
      rect(layer, x, a, x + s.width, b, tone.color, tone.opa, radius);
    }
  }
};

// ---- A ring
struct RingPart : Part {
  RingLook look;
  float share = NAN;
  explicit RingPart(Hue h) : Part(RING, h) {}
  void paint(lv_layer_t *layer, const lv_area_t &at, lv_obj_t *) override {
    const int w = lv_area_get_width(&at), h = lv_area_get_height(&at);
    // An open ring stands lower in its room: its feet are at three quarters of its height.
    const int d = look.whole ? std::min(w, h) : std::min(w, int(h / 0.885f));
    if (d < 4) return;
    // As small as a word it is still a ring: a third of it at most is line, so its middle stays open.
    const int suits = std::max(::ui::px(4), int(std::lround(d * 0.095f)));
    const int width = std::min(look.width > 0 ? look.width : suits, (d + 2) / 3);
    const float cx = at.x1 + w / 2.0f, cy = at.y1 + (look.whole ? h : d) / 2.0f;
    const float start = look.whole ? 270 : 140, sweep = look.whole ? 360 : 260;
    const Wash rest = wash(hue, QUIET);
    arc(layer, cx, cy, d / 2, width, start, start + sweep, rest.color, rest.opa);
    if (!std::isfinite(share)) return;
    const float s = std::clamp(share, 0.0f, 1.0f);
    if (s * sweep < 1.5f) {
      const float a = start * 3.14159265f / 180, r = d / 2.0f - width / 2.0f;
      disc(layer, cx + r * std::cos(a), cy + r * std::sin(a), width, colour(hue));
    } else arc(layer, cx, cy, d / 2, width, start, start + s * sweep, colour(hue), LV_OPA_COVER);
  }
};

// ---- A level
struct LevelPart : Part {
  LevelLook look;
  float share = NAN;
  explicit LevelPart(Hue h) : Part(LEVEL, h) {}
  void paint(lv_layer_t *layer, const lv_area_t &at, lv_obj_t *o) override {
    const int w = lv_area_get_width(&at), h = lv_area_get_height(&at);
    if (w < h || h < 2) return;
    const float to = std::isfinite(share) ? std::clamp(share, 0.0f, 1.0f) : NAN,
                from = std::clamp(look.from, 0.0f, 1.0f);
    // The marker is wider than the line it stands on, within the object's height.
    const bool marked = !look.range && (look.mark || look.scale != Scale::NONE);
    const int thick = marked ? std::max(2, h * 55 / 100) : h;
    const float y1 = at.y1 + (h - thick) / 2, y2 = y1 + thick;
    if (look.steps > 1) {
      const int gap = std::max(::ui::px(2), std::min(::ui::px(5), w / look.steps / 5));
      const int done = std::isfinite(to) ? int(std::lround(to * look.steps)) : 0;
      for (int i = 0; i < look.steps; ++i) {
        const float a = at.x1 + float(w + gap) * i / look.steps,
                    b = at.x1 + float(w + gap) * (i + 1) / look.steps - gap;
        const Wash rest = wash(hue, QUIET);
        rect(layer, a, y1, b, y2, i < done ? colour(hue) : rest.color, i < done ? LV_OPA_COVER : rest.opa, thick / 2);
      }
      return;
    }
    const bool scaled = look.scale != Scale::NONE && theme::shades();
    if (scaled && !look.range) scale(layer, at.x1, w, at.x1, at.x1 + w, y1, thick);
    else {
      const Wash rest = wash(hue, QUIET);
      rect(layer, at.x1, y1, at.x2 + 1, y2, rest.color, rest.opa, thick / 2);
      if (std::isfinite(to)) {
        // Never shorter than it is high, and within the track's ends.
        float a = at.x1 + from * w, b = at.x1 + to * w;
        if (b - a < thick) {
          const float middle = std::clamp((a + b) / 2, at.x1 + thick / 2.0f, at.x2 + 1 - thick / 2.0f);
          a = middle - thick / 2.0f;
          b = middle + thick / 2.0f;
        }
        if (scaled) scale(layer, at.x1, w, int(std::lround(a)), int(std::lround(b)), y1, thick);
        else rect(layer, a, y1, b, y2, colour(hue), LV_OPA_COVER, thick / 2);
      }
    }
    if (!marked || !std::isfinite(to)) return;
    const float r = h / 2.0f, x = at.x1 + r + to * (w - h);
    disc(layer, x, at.y1 + r, h, ground(o));
    disc(layer, x, at.y1 + r, std::max(3, h - 2 * std::max(2, ::ui::px(3))),
         look.scale != Scale::NONE ? plugin_dress::worn(o, theme::INK) : colour(hue));
  }
  // The scale's own colours on the track at x, w wide, as far as a to b is seen: each colour runs into the next.
  void scale(lv_layer_t *layer, int x, int w, int a, int b, float y, int h) {
    static constexpr Hue GOOD_BAD[] = {Hue::GREEN, Hue::YELLOW, Hue::ORANGE, Hue::RED, Hue::PURPLE},
                         COLD_WARM[] = {Hue::INDIGO, Hue::BLUE, Hue::TEAL, Hue::YELLOW, Hue::ORANGE, Hue::RED},
                         BAD_GOOD[] = {Hue::RED, Hue::ORANGE, Hue::YELLOW, Hue::GREEN};
    const Hue *hues = look.scale == Scale::GOOD_TO_BAD    ? GOOD_BAD
                      : look.scale == Scale::COLD_TO_WARM ? COLD_WARM
                                                          : BAD_GOOD;
    const int n = look.scale == Scale::GOOD_TO_BAD ? 5 : look.scale == Scale::COLD_TO_WARM ? 6 : 4;
    const int r = h / 2, y1 = int(std::lround(y)), start = x + r, wide = std::max(1, w - 2 * r);
    const float span = look.high > look.low ? look.high - look.low : 1;
    const auto shade = [&](int at) {
      const float place = std::clamp((float(at - start) / wide - look.low) / span, 0.0f, 1.0f) * (n - 1);
      const int i = std::min(int(place), n - 2);
      return lv_color_mix(colour(hues[i + 1]), colour(hues[i]), uint8_t(std::lround((place - i) * 255)));
    };
    const int last = b - r;
    int from = a + r;
    disc(layer, a + h / 2.0f, y1 + h / 2.0f, h, shade(from));
    disc(layer, b - h / 2.0f, y1 + h / 2.0f, h, shade(last));
    for (int i = 0; i <= n && from < last; ++i) {
      const int to = i < n ? std::min(last, start + int(wide * (look.low + span * i / (n - 1)))) : last;
      if (to <= from) continue;
      lv_draw_rect_dsc_t d;
      lv_draw_rect_dsc_init(&d);
      d.bg_opa = LV_OPA_COVER;
      d.bg_grad.dir = LV_GRAD_DIR_HOR;
      d.bg_grad.stops_count = 2;
      d.bg_grad.stops[0] = {shade(from), LV_OPA_COVER, 0};
      d.bg_grad.stops[1] = {shade(to), LV_OPA_COVER, 255};
      const lv_area_t part = {from, y1, to - 1, y1 + h - 1};
      lv_draw_rect(layer, &d, &part);
      from = to;
    }
  }
};

// ---- A ruler: the tape of Tessera's own meter card, painted by it
struct TapePart : Part {
  float value = NAN, low = 0, high = 100;
  explicit TapePart(Hue h) : Part(TAPE, h) {}
  void paint(lv_layer_t *layer, const lv_area_t &at, lv_obj_t *o) override {
    namespace mc = meter_card;
    meter_paint::Look v;
    auto &p = v.plan;
    p.tape = true;
    p.pointer = std::max(3, ::ui::px(4));
    p.over = ::ui::px(4);
    p.ruler = {p.pointer, p.over, lv_area_get_width(&at) - 2 * p.pointer, lv_area_get_height(&at) - p.over};
    const float span = high - low;
    if (!(span > 0) || !std::isfinite(span) || p.ruler.w < 20 || p.ruler.h < 8) return;
    mc::ruler_steps(p, span);
    v.value = std::isfinite(value) ? std::clamp(value, low, high) : NAN;
    v.low = low;
    v.high = high;
    v.own = line_hex(hue);
    v.colours.chosen = true;
    v.colours.colors[0] = v.own;
    v.ground = theme::of(ground(o));
    meter_paint::paint_tape(layer, v, at.x1, at.y1);
  }
};

// ---- An icon on its disc
struct BadgePart : Part {
  uint32_t icon = 0;
  bool small;
  explicit BadgePart(Hue h, bool s) : Part(BADGE, h), small(s) {}
  void paint(lv_layer_t *layer, const lv_area_t &at, lv_obj_t *) override {
    const int size = std::min(lv_area_get_width(&at), lv_area_get_height(&at));
    const uint32_t raw = line_hex(hue);
    const Wash rest = wash(hue, theme::dark ? 56 : 40);
    rect(layer, at.x1, at.y1, at.x1 + size, at.y1 + size, rest.color, rest.opa, LV_RADIUS_CIRCLE);
    const lv_font_t *face = font(small ? Font::ICON_SMALL : Font::ICON), *large = font(Font::ICON_LARGE);
    // A disc made larger than its own size has the large icon, where the board has this one.
    if (large && size * 100 >= lv_font_get_line_height(large) * 128 && covers(ui::icon(icon), Font::ICON_LARGE))
      face = large;
    if (!face || !icon) return;
    lv_font_glyph_dsc_t g;
    if (!lv_font_get_glyph_dsc(face, &g, icon, 0)) return;
    lv_draw_label_dsc_t d;
    lv_draw_label_dsc_init(&d);
    const std::string text = ui::icon(icon);
    d.font = face;
    d.color = lv_color_hex(raw);
    d.text = text.c_str();
    d.flag = LV_TEXT_FLAG_EXPAND;
    // The glyph's own ink on the disc's middle, not its line's box.
    const int line = lv_font_get_line_height(face);
    const int x = at.x1 + (size - g.box_w) / 2 - g.ofs_x,
              y = at.y1 + (size - g.box_h) / 2 - (line - face->base_line - g.ofs_y - g.box_h);
    const lv_area_t a = {x, y, x + g.adv_w, y + line - 1};
    draw_text::label(layer, d, a);
  }
};

// ---- A number with its unit
struct ValuePart : Part {
  lv_obj_t *number = nullptr, *unit = nullptr;
  Font face;
  bool before = false;
  std::string said;
  explicit ValuePart(Font f) : Part(VALUE, Hue::INK), face(f) {}
};

// The digits of a font: how high they are, and how far under the top of its line they start.
struct Cap {
  int height, above;
};

Cap cap_of(const lv_font_t *face) {
  lv_font_glyph_dsc_t g;
  if (!face || !lv_font_get_glyph_dsc(face, &g, '0', 0)) return {0, 0};
  return {g.box_h + std::min<int>(0, g.ofs_y), lv_font_get_line_height(face) - face->base_line - g.ofs_y - g.box_h};
}

Font unit_font(Font f) {
  switch (f) {
    case Font::DIGITS_PAGE:
    case Font::DIGITS_LARGE:
    case Font::DIGITS_CARD: return Font::VALUE;
    case Font::DIGITS: return Font::HEADLINE;
    case Font::VALUE: return Font::BODY_LARGE;
    default: return Font::BODY;
  }
}

// Between a number and its unit, by what is seen of the two: half the unit's height, as a space between words is. The
// unit stops growing at VALUE, and beside the digits of a page a gap of their size reads as two things.
int unit_gap(Font f) { return std::clamp(cap_height(unit_font(f)) / 2, 2, std::max(2, cap_height(f) / 5)); }

// The air a font has at the left of a text's first character and at the right of its last. It grows with the digits:
// beside a page's it is wider than the gap to the unit, and it sets the number in from the edge everything else stands
// on.
struct Sides {
  int left, right;
};

Sides sides_of(const std::string &text, const lv_font_t *face) {
  const auto air = [face](uint32_t letter) {
    lv_font_glyph_dsc_t g;
    if (!face || !letter || !lv_font_get_glyph_dsc(face, &g, letter, 0) || !g.box_w) return Sides{0, 0};
    return Sides{std::max<int>(0, g.ofs_x), std::max<int>(0, int(g.adv_w) - g.ofs_x - g.box_w)};
  };
  uint32_t first = 0, last = 0;
  size_t i = 0;
  while (uint32_t letter = header_bar::next_codepoint(text, i)) {
    if (!first) first = letter;
    last = letter;
  }
  return {air(first).left, air(last).right};
}

// How much nearer the digits of a large number stand than their font sets them. A font gives every digit the same
// width, so that columns line up; alone and large, "11" falls apart into two ones and its unit seems to belong to the
// last. The narrowest gap of the number becomes half as wide again as between two zeros. A time keeps its columns: it
// ticks.
int nearer(const std::string &number, Font f) {
  const lv_font_t *face = font(f);
  if (f == Font::HEADLINE || f == Font::TITLE || f == Font::BODY_LARGE || f == Font::BODY || !face ||
      number.size() < 2 || number.find_first_not_of("0123456789") != std::string::npos)
    return 0;
  const auto gap = [face](char left, char right) {
    lv_font_glyph_dsc_t a, b;
    if (!lv_font_get_glyph_dsc(face, &a, left, 0) || !lv_font_get_glyph_dsc(face, &b, right, 0)) return 0;
    return int(a.adv_w) - a.ofs_x - a.box_w + b.ofs_x;
  };
  int least = gap(number[0], number[1]);
  for (size_t i = 2; i < number.size(); ++i) least = std::min(least, gap(number[i - 1], number[i]));
  return std::max(0, least - gap('0', '0') * 3 / 2);
}

// How wide a number is by what is seen of it.
int number_width(const std::string &number, Font f) {
  const lv_font_t *face = font(f);
  if (!face || number.empty()) return 0;
  const Sides air = sides_of(number, face);
  return std::max(0,
                  rt::text_width(number, face) - air.left - air.right - nearer(number, f) * (int(number.size()) - 1));
}

void lay_value(lv_obj_t *o, ValuePart &v) {
  const lv_font_t *big = font(v.face), *small = font(unit_font(v.face));
  const Cap cap = cap_of(big), low = cap_of(small);
  const std::string number = lv_label_get_text(v.number), unit = lv_label_get_text(v.unit);
  const int wide = number_width(number, v.face), closer = nearer(number, v.face),
            more = unit.empty() ? 0 : rt::text_width(unit, small);
  const int gap = unit.empty() ? 0 : unit_gap(v.face);
  if (lv_obj_get_style_text_letter_space(v.number, LV_PART_MAIN) != -closer)
    lv_obj_set_style_text_letter_space(v.number, -closer, LV_PART_MAIN);
  // A currency stands at the number's top, a unit behind it on its foot.
  lv_obj_set_pos(v.number, (v.before ? more + gap : 0) - sides_of(number, big).left, -cap.above);
  lv_obj_set_pos(v.unit, v.before ? 0 : wide + gap, v.before ? -low.above : cap.height - low.height - low.above);
  lv_obj_set_size(o, wide + gap + more, cap.height);
}

}  // namespace

// ---- What a plugin calls
lv_color_t hue(Hue h) { return colour(h); }
lv_color_t pigment(Hue h) { return lv_color_hex(theme::pigment(static_cast<size_t>(h))); }

void set_color(lv_obj_t *o, Hue h) {
  if (!o) return;
  theme::LookOf look(o);
  if (auto *part = any_part(o)) {
    if (part->kind == Part::VALUE) return set_color(static_cast<ValuePart *>(part)->number, h);
    if (part->hue == h) return;
    part->hue = h;
    lv_obj_invalidate(o);
    return;
  }
  if (lv_obj_check_type(o, &lv_label_class))
    rt::set_color(o, LV_STYLE_TEXT_COLOR, lv_color_hex(theme::hue_words(static_cast<size_t>(h), theme::of(ground(o)))));
  else rt::set_color(o, LV_STYLE_BG_COLOR, colour(h));
  plugin_dress::note(o, plugin_note::HUE, static_cast<uint8_t>(h));
}

lv_obj_t *graph(lv_obj_t *parent, Hue h) { return put(parent, new GraphPart(h)); }
void set_graph(lv_obj_t *o, Values values, const GraphLook &look) {
  auto *g = part_of<GraphPart>(o, Part::GRAPH);
  if (!g) return;
  const auto &was = g->look;
  if (same(values.data, values.count, g->values) && same(was.low, look.low) && same(was.high, look.high) &&
      same(was.now, look.now) && same(was.line, look.line) && was.area == look.area && was.dot == look.dot)
    return;
  g->values.assign(values.data, values.data + values.count);
  g->look = look;
  g->stale = true;
  lv_obj_invalidate(o);
}

Point graph_point(lv_obj_t *o, int index) {
  auto *g = part_of<GraphPart>(o, Part::GRAPH);
  if (!g || index < 0 || index >= int(g->values.size()) || !std::isfinite(g->values[index])) return {-1, -1};
  lv_obj_update_layout(o);
  const bool stale = g->stale;
  g->place(lv_obj_get_width(o), lv_obj_get_height(o));
  g->stale = stale || g->stale;
  return {int(std::lround(g->x_of(float(index)))), int(std::lround(g->y_of(g->values[index])))};
}

lv_obj_t *bars(lv_obj_t *parent, Hue h) { return put(parent, new BarsPart(h)); }
void set_bars(lv_obj_t *o, Values values, const BarsLook &look) {
  auto *b = part_of<BarsPart>(o, Part::BARS);
  if (!b) return;
  const auto &was = b->look;
  const size_t floors = look.floors ? values.count : 0, hues = look.hues ? values.count : 0;
  if (same(values.data, values.count, b->values) && same(look.floors, floors, b->floors) &&
      same(look.hues, hues, b->hues) && same(was.low, look.low) && same(was.high, look.high) && was.now == look.now)
    return;
  b->values.assign(values.data, values.data + values.count);
  b->floors.assign(look.floors, look.floors + floors);
  b->hues.assign(look.hues, look.hues + hues);
  b->look = look;
  lv_obj_invalidate(o);
}

Span bar_span(lv_obj_t *o, int index) {
  auto *b = part_of<BarsPart>(o, Part::BARS);
  if (!b || index < 0 || index >= int(b->values.size())) return {};
  lv_obj_update_layout(o);
  return b->span(index, lv_obj_get_width(o));
}

lv_obj_t *ring(lv_obj_t *parent, Hue h, const RingLook &look) {
  auto *part = new RingPart(h);
  part->look = look;
  return put(parent, part);
}

void set_ring(lv_obj_t *o, float share) {
  auto *r = part_of<RingPart>(o, Part::RING);
  if (!r || same(r->share, share)) return;
  r->share = share;
  lv_obj_invalidate(o);
}

lv_obj_t *level(lv_obj_t *parent, Hue h) { return put(parent, new LevelPart(h)); }
void set_level(lv_obj_t *o, float share, const LevelLook &given) {
  auto *l = part_of<LevelPart>(o, Part::LEVEL);
  if (!l) return;
  // A week of seven equal days divides by zero, and a value may be missing: without its start a stretch is not drawn,
  // and a scale without its ends lies on the whole track.
  LevelLook look = given;
  if (!std::isfinite(look.from)) look.from = 0, share = NAN;
  const auto far = [](float v) { return !(std::fabs(v) <= 1000); };
  if (far(look.low) || far(look.high)) look.low = 0, look.high = 1;
  const auto &was = l->look;
  if (same(l->share, share) && was.from == look.from && was.mark == look.mark && was.steps == look.steps &&
      was.scale == look.scale && was.range == look.range && was.low == look.low && was.high == look.high)
    return;
  l->share = share;
  l->look = look;
  lv_obj_invalidate(o);
}

lv_obj_t *tape(lv_obj_t *parent, Hue h) { return put(parent, new TapePart(h)); }
void set_tape(lv_obj_t *o, float value, float low, float high) {
  auto *t = part_of<TapePart>(o, Part::TAPE);
  if (!t || (same(t->value, value) && same(t->low, low) && same(t->high, high))) return;
  t->value = value;
  t->low = low;
  t->high = high;
  lv_obj_invalidate(o);
}

lv_obj_t *badge(lv_obj_t *parent, uint32_t icon, Hue h, bool small) {
  auto *part = new BadgePart(h, small);
  part->icon = icon;
  auto *o = put(parent, part);
  const lv_font_t *face = font(small ? Font::ICON_SMALL : Font::ICON);
  const int size = face ? lv_font_get_line_height(face) * (small ? 150 : 128) / 100 : mm(7);
  lv_obj_set_size(o, size, size);
  return o;
}

void set_badge(lv_obj_t *o, uint32_t icon, Hue h) {
  auto *b = part_of<BadgePart>(o, Part::BADGE);
  if (!b || (b->icon == icon && b->hue == h)) return;
  b->icon = icon;
  b->hue = h;
  lv_obj_invalidate(o);
}

lv_obj_t *value(lv_obj_t *parent, Font f) {
  auto *part = new ValuePart(f);
  auto *o = put(parent, part);
  lv_obj_add_flag(o, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
  part->number = label(o, f);
  part->unit = label(o, unit_font(f), theme::MUTED);
  lv_obj_set_size(o, 0, cap_height(f));
  lv_obj_refresh_ext_draw_size(o);
  return o;
}

void set_value(lv_obj_t *o, const std::string &number, const std::string &unit, bool before) {
  auto *v = part_of<ValuePart>(o, Part::VALUE);
  if (!v) return;
  const std::string said = number + "\n" + unit + (before ? "<" : ">");
  if (v->said == said) return;
  v->said = said;
  v->before = before;
  set_text(v->number, number);
  set_text(v->unit, unit);
  lay_value(o, *v);
}

void set_value_font(lv_obj_t *o, Font f) {
  auto *v = part_of<ValuePart>(o, Part::VALUE);
  if (!v || v->face == f) return;
  v->face = f;
  set_font(v->number, f);
  set_font(v->unit, unit_font(f));
  lay_value(o, *v);
}

int value_width(const std::string &number, const std::string &unit, Font f) {
  const int gap = unit.empty() ? 0 : unit_gap(f);
  return number_width(number, f) + gap + (unit.empty() ? 0 : text_width(unit, unit_font(f)));
}

int cap_height(Font f) { return cap_of(font(f)).height; }
int cap_top(Font f) { return cap_of(font(f)).above; }

void show(lv_obj_t *part, bool there) {
  if (part) rt::set_hidden(part, !there);
}

int put(lv_obj_t *o, int x, int y, int width) {
  if (!o) return y;
  if (width > 0) lv_obj_set_width(o, width);
  lv_obj_update_layout(o);
  const int h = lv_obj_get_height(o);
  int above = 0, seen = h;
  if (lv_obj_check_type(o, &lv_label_class)) {
    const lv_font_t *face = lv_obj_get_style_text_font(o, LV_PART_MAIN);
    const Cap cap = cap_of(face);
    if (cap.height) {
      above = cap.above;
      seen = std::max(0, h - int(lv_font_get_line_height(face))) + cap.height;
    }
  }
  if (y == FOOT) y = lv_obj_get_content_height(lv_obj_get_parent(o)) - seen;
  lv_obj_set_pos(o, x, y - above);
  return y + seen;
}

Font fit(const std::string &text, int width, int height, const std::string &unit) {
  for (Font f : {Font::DIGITS_PAGE, Font::DIGITS_LARGE, Font::DIGITS_CARD, Font::DIGITS, Font::VALUE, Font::HEADLINE,
                 Font::BODY_LARGE})
    if (cap_height(f) <= height && covers(text, f) && value_width(text, unit, f) <= width) return f;
  return Font::TITLE;
}

}  // namespace tessera::ui

// ---- What a plugin's words and blocks wear (plugin_dress.h)
namespace plugin_dress {
namespace {
// The colour an object has of itself: of its words for a label, of its ground for a block.
uint16_t shown(lv_obj_t *obj) {
  lv_style_value_t is;
  const lv_style_prop_t prop = lv_obj_check_type(obj, &lv_label_class) ? LV_STYLE_TEXT_COLOR : LV_STYLE_BG_COLOR;
  if (lv_obj_get_local_style_prop(obj, prop, &is, LV_PART_MAIN) != LV_STYLE_RES_FOUND) return 0;
  return plugin_note::shown(is.color.red, is.color.green, is.color.blue);
}
}  // namespace

void note(lv_obj_t *obj, uint8_t wears, uint8_t value) {
  if (!obj) return;
  const auto was = reinterpret_cast<uintptr_t>(lv_obj_get_user_data(obj));
  if (was && !plugin_note::is_note(was)) return;  // the plugin keeps something of its own there
  const uintptr_t is = plugin_note::pack({wears, value, shown(obj)});
  if (is != was) lv_obj_set_user_data(obj, reinterpret_cast<void *>(is));
}

lv_obj_t *words(lv_obj_t *obj) {
  auto *part = tessera::ui::any_part(obj);
  return part && part->kind == tessera::ui::Part::VALUE ? static_cast<tessera::ui::ValuePart *>(part)->number : obj;
}

void paint(lv_obj_t *room) {
  if (!room) return;
  for (uint32_t i = 0; i < lv_obj_get_child_count(room); ++i) {
    auto *obj = lv_obj_get_child(room, int32_t(i));
    paint(obj);
    const auto data = reinterpret_cast<uintptr_t>(lv_obj_get_user_data(obj));
    if (!plugin_note::is_note(data)) continue;
    const plugin_note::Note is = plugin_note::unpack(data);
    if (is.color != shown(obj)) continue;  // the plugin gave it a colour of its own, which its on_theme looks after
    const bool label = lv_obj_check_type(obj, &lv_label_class);
    const auto role = static_cast<theme::Role>(is.value);
    if (is.wears == plugin_note::HUE) {
      tessera::ui::set_color(obj, static_cast<tessera::Hue>(is.value));
    } else if (is.wears >= plugin_note::TONE) {
      const auto tone = static_cast<tessera::Tone>(is.wears - plugin_note::TONE);
      if (label) tessera::ui::set_tone(obj, tone, role);
      else tessera::ui::set_fill(obj, tone, role);
    } else if (label) {
      tessera::ui::set_color(obj, role);
    } else {
      theme::LookOf look(obj);
      runtime_tiles::set_color(obj, LV_STYLE_BG_COLOR, worn(lv_obj_get_parent(obj), role));
      note(obj, plugin_note::ROLE, is.value);
    }
  }
}

}  // namespace plugin_dress
#endif
