#pragma once
// A cover drawn as a window: the styles Window and Real (docs/COVERS.md, "The drawn styles").
//
// What is behind the cover (the wall, the frame, the view through the glass) is worked out once into a picture, `back`.
// Every frame copies it and lays the cloth, the slats, the boards or the gate over it from small tables: a fold's light
// is one table of 256 steps that each column reads at its own place, a colour is a ramp from dark to light. So a frame
// costs a few table reads a pixel and no arithmetic in fractions, and can follow a finger.
//
// What it knows: sizes in pixels, millimetres as pixels, a palette, the light outside and how a cover moves. What it
// does not know: LVGL, an entity, the theme. Pure, so tests/test_cover_scene.cpp runs it on a PC, and
// tools/render/run.py --only cover shows its pictures.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <type_traits>
#include <vector>
#include "cover_look.h"
#include "rgb565.h"
#include "roomy.h"

namespace cover_scene {
using cover_look::Kind;
using cover_look::Light;
using cover_look::Track;
using cover_look::Way;
using namespace rgb565;

// ---- what is asked for
struct Palette {
  uint32_t high = 0, low = 0, far = 0, near = 0, orb = 0, cloud = 0;  // the sky from top to horizon, hills, sun or moon
  uint32_t wall = 0, frame = 0, frame_low = 0;                        // around the glass
  uint32_t cloth_dark = 0, cloth = 0, cloth_light = 0;                // what covers it, in shade and in light
  uint32_t second = 0;                                                // an awning's other stripe
  uint32_t road = 0, lamp = 0;                          // a drive up to a gate or a garage; a window far away
  uint32_t metal_dark = 0, metal = 0, metal_light = 0;  // its rod, cassette and bottom bar
};

struct Spec {
  int w = 0, h = 0, radius = 0;
  float mm = 6.5f;  // pixels of a millimetre
  Kind kind = cover_look::CURTAIN;
  Way way = cover_look::SIDES;
  Light light = cover_look::DAY;
  bool real = false;    // a wall of plaster, woven cloth and a room that darkens; else a flat drawing on the card
  bool slats = false;   // a blind's slats alone, shut and seen from near by: the window of their tilt
  uint32_t ground = 0;  // the card's colour, which shows around it and at its corners
  Palette colors;
  bool operator==(const Spec &o) const {
    return w == o.w && h == o.h && radius == o.radius && mm == o.mm && kind == o.kind && way == o.way &&
           light == o.light && real == o.real && slats == o.slats && ground == o.ground &&
           !std::memcmp(&colors, &o.colors, sizeof colors);
  }
};

// One moment of it. `lag` and `swing` in two hundredths of its height, as Home Assistant's drawing counts.
struct Moment {
  float covered = 0, tilt = 40, velocity = 0, phase = 0;
  bool quick = false;  // it moves, on a large glass: the folds are worked out once for every four rows of them
  bool operator==(const Moment &o) const {
    return covered == o.covered && tilt == o.tilt && velocity == o.velocity && phase == o.phase && quick == o.quick;
  }
};

struct Box {
  float x = 0, y = 0, w = 0, h = 0;
  float right() const { return x + w; }
  float bottom() const { return y + h; }
};

// ---- where everything stands
struct Geometry {
  Box frame, glass, rail;    // the window's frame, its panes, and the rod or the cassette
  float sash = 0, sill = 0;  // how thick the frame is, and the board under it (0 for none)
  int panes = 1;
  // From the side: the room between the rod's ends, the top of the cloth and its hem.
  float left = 0, width = 0, top = 0, hem = 0, gathered = 0;
  int folds = 0;  // of one half
  // From above or below: the strip it runs in, and its bottom bar.
  Box run;
  float bar = 0;
  Track track;       // the moving edge, where its handle stands
  float middle = 0;  // the handle's place across the way it moves
  float gauge = 0;   // of slats alone: the width of the rail their handle runs along
  float gap = 0;     // of a window of two sashes: half the room between them
};

// How much of its length a sash that stands wide open still shows, seen from the room.
constexpr float WIDE_OPEN = 0.34f;
// How much smaller its free side would look swung out all the way.
constexpr float SMALLER = 0.13f;
inline Geometry layout(const Spec &s) {
  using namespace cover_look;
  Geometry g;
  const float m = s.mm, W = s.w, H = s.h;
  if (s.slats) {
    // The frame and the slats in it; nothing hangs from anything, and the handle runs along a rail at the right.
    const float edge = s.real ? std::clamp(H * 0.03f, 2.0f, m) : 0;
    g.sash = std::clamp(H / (s.real ? 26 : 28), 2.0f, std::max(2.0f, m * (s.real ? 2.2f : 1.5f)));
    g.frame = {edge, edge, W - 2 * edge, H - 2 * edge};
    g.glass = {g.frame.x + g.sash, g.frame.y + g.sash, g.frame.w - 2 * g.sash, g.frame.h - 2 * g.sash};
    g.run = g.glass;
    g.gauge = std::clamp(g.glass.w * 0.16f, m * 1.4f, std::max(m * 1.4f, m * 2.6f));
    const float keep = std::max(m * 2.4f, g.gauge);
    g.track = {g.glass.y + keep, g.glass.bottom() - keep, H};
    g.middle = g.glass.right() - g.gauge / 2 - std::max(2.0f, m * 0.8f);
    return g;
  }
  if (s.kind == CASEMENT) {
    // A frame as wide as every cover has it, and the opening its sash swings in. Only a single sash hung at its side
    // keeps the width of a window that can turn that way. The sash hangs in its hinges at the side it closes from; wide
    // open it still shows a third of itself, seen from its edge.
    const bool lies = across(s.way);
    const float edge = s.real ? std::clamp(H * 0.075f, 4.0f, m * 4) : std::max(1.0f, m * 0.4f);
    g.sash = std::clamp(H / 28, 2.0f, std::max(2.0f, m * (s.real ? 1.8f : 1.3f)));
    g.sill = std::max(3.0f, g.sash);
    const float high = H - 2 * edge - g.sill * 0.6f, room = W - 2 * edge - m * 1.8f,
                wide = lies && s.way != SIDES ? std::min(room, high * 1.9f) : room;
    g.frame = {(W - wide) / 2, edge, wide, high};
    g.glass = {g.frame.x + g.sash, g.frame.y + g.sash, g.frame.w - 2 * g.sash, g.frame.h - 2 * g.sash};
    g.run = g.glass;
    const Box &o = g.glass;
    g.bar = std::clamp(std::min(o.w, o.h) / 11, 3.0f, std::max(3.0f, m * 3));
    g.gap = s.way == SIDES ? std::max(0.5f, m * 0.08f) : 0;
    const float full = (lies ? o.w : o.h) * (s.way == SIDES ? 0.5f : 1.0f) - g.gap,
                from = lies ? (s.way == RIGHT ? o.right() : o.x) : (s.way == UP ? o.bottom() : o.y),
                back = s.way == RIGHT || s.way == UP ? -1.0f : 1.0f;
    g.track = {from + back * (full * WIDE_OPEN - g.bar / 2), from + back * (full - g.bar / 2), lies ? W : H};
    g.middle = lies ? o.y + o.h / 2 : W / 2;
    return g;
  }
  const bool side = across(s.way), gate = s.kind == GATE, garage = s.kind == GARAGE, up = s.way == UP;
  const float e = s.real ? std::clamp(H * 0.075f, 4.0f, m * 4) : 0;  // the wall around the window
  const float rail = side ? std::clamp(H / (s.real ? 34 : 24), 3.0f, std::max(3.0f, m * 1.6f))
                          : std::clamp(H / 11, 6.0f, std::max(6.0f, m * 3.6f));
  const float end = s.real ? e * 0.9f : side ? rail * 0.9f : 0;  // the wall beside the rod's ends
  const float ry = up ? H - e - rail : s.real ? e * (side ? 0.8f : 0.7f) : 0;
  g.rail = {end, ry, W - 2 * end, rail};
  g.sash = gate && s.real ? 0 : std::clamp(H / (s.real ? 26 : 28), 2.0f, std::max(2.0f, m * (s.real ? 2.2f : 1.5f)));
  const float wing = gate ? 0 : side ? std::max(m * 2, W * 0.07f) : m * 1.1f;
  if (gate) {
    g.frame = {0, 0, W, H};
  } else {
    const float top = side ? ry + rail + std::max(3.0f, m * 2) : up ? e * 0.8f : ry + rail * 0.5f;
    const float low = up ? ry + rail * 0.5f : H - (s.real ? e * 1.35f : std::max(3.0f, side ? m * 1.6f : m * 0.6f));
    g.frame = {g.rail.x + wing, top, g.rail.w - 2 * wing, low - top};
    g.sill = up ? 0 : std::max(3.0f, g.sash * 0.8f);
  }
  g.glass = {g.frame.x + g.sash, g.frame.y + g.sash, g.frame.w - 2 * g.sash, g.frame.h - 2 * g.sash};
  g.panes = gate || garage ? 1 : std::clamp(int(std::lround(g.glass.w / std::max(1.0f, g.glass.h * 0.82f))), 1, 4);
  const float fold = std::max(9.0f, m * (s.real ? 7.0f : 6.0f));
  if (side) {
    g.left = gate ? g.glass.x : g.rail.x + rail * 0.6f;
    g.width = W - 2 * g.left;
    g.top = gate ? g.glass.y + g.glass.h * 0.26f : ry + rail * 0.6f;
    g.hem = gate ? g.glass.bottom() : s.real ? H - e * 0.62f : H;
    const float half = s.way == SIDES ? g.width / 2 : g.width;
    g.folds = s.way == SIDES ? std::clamp(int(std::lround(half / fold)), 3, 9)
                             : std::clamp(int(std::lround(half / fold)), 5, 17);
    g.gathered = std::min(half * 0.6f, gate ? std::max(m * 2, half * 0.10f)
                                            : std::max(wing + g.sash * 0.6f, half * (s.way == SIDES ? 0.17f : 0.11f)));
    g.track.length = W;
    if (s.way == RIGHT) g.track.open = g.left + g.width - g.gathered, g.track.shut = g.left;
    else g.track.open = g.left + g.gathered, g.track.shut = g.left + half;
    g.middle = gate ? (g.top + g.hem) / 2 : g.rail.bottom() + (g.hem - g.rail.bottom()) * 0.5f;
  } else {
    g.bar = std::clamp(H / 24, 3.0f, std::max(3.0f, m * 2));
    const float top = up ? g.frame.y + g.sash * 0.5f : ry + rail * 0.75f,
                low = up ? ry + rail * 0.25f : g.frame.bottom() - g.sash * 0.35f;
    g.run = {g.frame.x + g.sash * 0.4f, top, g.frame.w - g.sash * 0.8f, low - top};
    g.track.length = H;
    const float least = g.bar + (up ? rail * 0.25f : rail * 0.25f);
    if (up) g.track.open = low - least + g.bar / 2, g.track.shut = top + g.bar / 2;
    else g.track.open = top + least - g.bar / 2, g.track.shut = low - g.bar / 2;
    g.middle = W / 2;
  }
  return g;
}

// ---- what does not change from frame to frame: noise and a woven cloth
inline uint32_t scatter(int x, int y) {
  uint32_t h = uint32_t(x) * 374761393u + uint32_t(y) * 668265263u;
  h = (h ^ (h >> 13)) * 1274126177u;
  return h ^ (h >> 16);
}

inline float noise(float x, float y) {
  const int ix = int(std::floor(x)), iy = int(std::floor(y));
  float fx = x - ix, fy = y - iy;
  fx = fx * fx * (3 - 2 * fx);
  fy = fy * fy * (3 - 2 * fy);
  auto at = [](int a, int b) { return (scatter(a, b) & 0xFFFF) / 65535.0f; };
  return (at(ix, iy) * (1 - fx) + at(ix + 1, iy) * fx) * (1 - fy) +
         (at(ix, iy + 1) * (1 - fx) + at(ix + 1, iy + 1) * fx) * fy;
}

inline float clouds(float x, float y) {
  return noise(x, y) * 0.58f + noise(x * 2.1f, y * 2.1f) * 0.28f + noise(x * 4.3f, y * 4.3f) * 0.14f;
}

// ---- the light of a room, in amounts of light and not of colour, for the style Real
struct Lux {
  float r = 0, g = 0, b = 0;
};

inline Lux operator+(Lux a, Lux b) { return {a.r + b.r, a.g + b.g, a.b + b.b}; }
inline Lux operator*(Lux a, float k) { return {a.r * k, a.g * k, a.b * k}; }
inline Lux operator*(Lux a, Lux b) { return {a.r * b.r, a.g * b.g, a.b * b.b}; }
inline Lux blend(Lux a, Lux b, float k) { return a * (1 - k) + b * k; }
inline Lux lux(uint32_t c) {
  auto f = [](uint32_t v) {
    const float x = (v & 255) / 255.0f;
    return x * x * (0.7f * x + 0.3f) * 1.0f;
  };  // near x^2.2, without pow
  return {f(c >> 16), f(c >> 8), f(c)};
}

inline Rgb seen(Lux l) {
  auto f = [](float v) {
    v = v / (1 + 0.10f * v);
    return uint8_t(std::pow(clamp01(v), 1 / 2.3f) * 255 + 0.5f);
  };
  return {f(l.r), f(l.g), f(l.b)};
}

// A colour from shade to light in 256 steps, ready for the glass.
using Ramp = std::array<uint16_t, 256>;
inline uint16_t bare(Rgb c) {
  return uint16_t((c.r * 31 + 127) / 255 << 11 | (c.g * 63 + 127) / 255 << 5 | (c.b * 31 + 127) / 255);
}

inline Ramp ramp_of(uint32_t dark, uint32_t mid, uint32_t light) {
  Ramp r;
  for (int i = 0; i < 256; ++i)
    r[i] = bare(i < 128 ? mix(rgb(dark), rgb(mid), i / 128.0f) : mix(rgb(mid), rgb(light), (i - 128) / 127.0f));
  return r;
}

// The same of a stuff under a light: step 160 is the stuff fully lit.
constexpr int LIT = 160;
inline Ramp ramp_lit(uint32_t stuff, Lux light) {
  Ramp r;
  const Lux s = lux(stuff) * light;
  for (int i = 0; i < 256; ++i) r[i] = bare(seen(s * (float(i) / LIT)));
  return r;
}

class Scene {
 public:
  Spec spec;
  Geometry at;
  // How long the last build took for each of its parts, in microseconds, where the caller gave a clock (the screen's
  // log, module_cover_window.cpp): the memory, the tables, the wall, the frame, the view, the rest.
  static inline uint32_t (*clock)() = nullptr;
  uint32_t took[6]{};
  void lap(int part) {
    if (!clock) return;
    static uint32_t last = 0;
    const uint32_t now = clock();
    if (part >= 0) took[part] = now - last;
    last = now;
  }
  // Rows of the view worked out by two at once where the caller gave a way (module_cover_window.cpp: the other core of
  // a chip with two), else here: `fn(ctx, first, step)` for the rows first, first + step, ... below n, every row once.
  // Each takes every other row, so both have as much of the sun and the hills. A row is written by one alone, and all
  // of them only read what stands still.
  using Rows = void (*)(void *ctx, int first, int step);
  static inline void (*split)(Rows fn, void *ctx) = nullptr;
  template <class F>
  static void rows(int n, F &&f) {
    using G = std::remove_reference_t<F>;
    if (!split || n < 64) {
      f(0, 1);
      return;
    }
    split([](void *c, int first, int step) { (*static_cast<G *>(c))(first, step); }, static_cast<void *>(&f));
  }
  // Works out what stands still. False when there is no memory for it.
  bool build(const Spec &s) {
    spec = s;
    lap(-1);
    at = layout(s);
    const size_t pixels = size_t(s.w) * s.h;
    if (at.glass.w < 4 || at.glass.h < 4 || s.w < 5 * s.mm || s.h < 5 * s.mm) return false;  // no room for a window
    if (room_ < pixels) {
      release();
      back_ = static_cast<uint16_t *>(roomy::allocate(pixels * 2));
      room_ = back_ ? pixels : 0;
      if (!back_) return false;
    }
    lap(0);
    tables();
    lap(1);
    paint_back();
    lap(5);
    return true;
  }
  // The card under it changed its colour (a finger on the card): the pixels that are the card follow, without building
  // the view again.
  void reground(uint32_t color) {
    const uint16_t from = bare(rgb(spec.ground)), to = bare(rgb(color));
    spec.ground = color;
    if (!spec.real && from != to)
      for (size_t i = 0, n = size_t(spec.w) * spec.h; i < n; ++i)
        if (back_[i] == from) back_[i] = to;
  }
  void release() {
    if (back_) roomy::release(back_);
    back_ = nullptr;
    room_ = 0;
  }
  size_t bytes() const { return room_ * 2; }
  const uint16_t *back() const { return back_; }
  Scene() = default;
  ~Scene() { release(); }
  Scene(const Scene &) = delete;
  Scene &operator=(const Scene &) = delete;

  // The whole picture at a moment, into `out` (w x h).
  void paint(uint16_t *out, const Moment &now) { paint(Into{out, W(), 0, 0, W(), H()}, now); }
  // Or a part of it. What the cloth hides is not copied first: on a large glass the memory is what a frame waits for.
  void paint(const Into &out, const Moment &now) {
    const float covered = clamp01(now.covered);
    const bool across = cover_look::across(spec.way);
    if (across) sway(now);
    under(out, covered, now);
    if (spec.kind == cover_look::CASEMENT) {
      const bool far = spec.way == cover_look::RIGHT || spec.way == cover_look::UP;
      sash(out, covered, far);
      if (spec.way == cover_look::SIDES) sash(out, covered, true);
    } else if (across) {
      const float reach = at.gathered + (std::fabs(at.track.shut - at.track.open)) * covered;
      if (spec.kind == cover_look::GATE) {
        if (spec.way != cover_look::RIGHT) leaf(out, reach, false);
        if (spec.way != cover_look::LEFT) leaf(out, reach, true);
      } else {
        folds(reach, covered);
        if (spec.way != cover_look::RIGHT) cast(out, reach, false);
        if (spec.way != cover_look::LEFT) cast(out, reach, true);
        // Two halves meet in the middle pixel: the second one keeps it.
        if (spec.way != cover_look::RIGHT) cloth(out, reach, false, now.quick);
        if (spec.way != cover_look::LEFT) cloth(out, reach, true, now.quick);
      }
    } else {
      falls(out, covered, now.tilt);
    }
    corners(out);
  }
  // How much of its daylight the room keeps, and that in the 64 steps the wall is dimmed in.
  static float daylight(Light light) {
    return light == cover_look::NIGHT ? 0.10f : light == cover_look::DUSK ? 0.55f : 1.0f;
  }
  static float gloom(const Spec &spec, float covered, float tilt) {
    if (!spec.real || see_through(spec.kind) || spec.light == cover_look::NIGHT) return 1;
    const float day = daylight(spec.light), open = 1 - covered,
                slit = spec.kind == cover_look::BLIND ? tilt / 100 * 0.6f * covered : 0;
    return (0.44f + 0.62f * day * (0.36f + 0.64f * clamp01(open + slit))) / (0.44f + 0.62f * day);
  }
  // A gate stands outside and a window lets the light in, shut as well: neither darkens the room.
  static bool see_through(Kind kind) { return kind == cover_look::GATE || kind == cover_look::CASEMENT; }
  static uint32_t dimmed(float gloom) { return uint32_t(std::lround(64 * std::pow(gloom, 1 / 2.2f))); }  // of 64
  // Where the rings of a curtain on its rod stand.
  int rings(float covered, float *x, int most) const {
    if (!cover_look::across(spec.way) || see_through(spec.kind)) return 0;
    const float reach = at.gathered + std::fabs(at.track.shut - at.track.open) * clamp01(covered),
                step = reach / at.folds;
    if (step < at.rail.h * 1.5f) return 0;
    int n = 0;
    for (int i = 0; i < at.folds; ++i) {
      const float along = step * (i + 0.5f);
      if (spec.way != cover_look::RIGHT && n < most) x[n++] = at.left + along;
      if (spec.way != cover_look::LEFT && n < most) x[n++] = at.left + at.width - along;
    }
    return n;
  }

 private:
  uint16_t *back_ = nullptr;
  size_t room_ = 0;
  Ramp cloth_, second_, metal_, wall_, wood_;
  Lux room_light_, sun_;
  float day_ = 1;                    // how much light comes in: 1 by day, a tenth at night
  std::array<uint8_t, 256> fold_{};  // a fold's light by its phase, for this moment
  std::array<int16_t, 256> wave_{};  // how far the hem hangs by its phase, in sixteenths of a pixel
  std::array<int8_t, 256> weave_{};  // 16 by 16 threads
  static constexpr int BESIDE = 40;
  roomy::List<uint16_t> phase_;  // the phase of every column of one half
  roomy::List<uint8_t> glow_x_, glow_y_, shade_y_, side_;
  roomy::List<int16_t> lean_, wander_;  // per row: how far the free edge swings (sixteenths), and how the folds drift
  roomy::List<uint8_t> slat_, light_;   // per row of a blind: how much of it a slat covers (of 32), and its light
  std::array<uint16_t, 256 + 2 * BESIDE>
      tone_{};                // the cloth's colours with their ends drawn out, so a thread needs no clamp
  roomy::List<uint8_t> run_;  // a row of folds, lit, for the four rows it stands for
  // A line of a sash, by how far it lies from the hinges: how much of it is there, its half width, how wide its stiles
  // are, how far it is from the rails and from the two ends (below nothing: past the free one), and its gleam.
  struct Line {
    float on, wide, stile, inner, end, gleam;
  };
  roomy::List<Line> lines_;
  bool swinging_ = false;
  int least_lean_ = 0;

  int W() const { return spec.w; }
  int H() const { return spec.h; }
  static int dither(int x, int y) { return (BAYER[y & 3][x & 3] >> 1) - 3; }

  void tables() {
    using namespace cover_look;
    const Palette &c = spec.colors;
    day_ = daylight(spec.light);
    if (spec.real) {
      sun_ = lux(c.orb);
      // By day the room takes its light from the window; in the evening a lamp is on.
      room_light_ = spec.light == NIGHT ? Lux{0.46f, 0.38f, 0.30f}
                                        : blend(Lux{0.76f, 0.80f, 0.88f}, Lux{1.0f, 0.92f, 0.78f}, 0.55f) * 1.12f *
                                              (0.44f + 0.62f * day_);
      cloth_ = ramp_lit(c.cloth, room_light_);
      second_ = ramp_lit(c.second, room_light_);
      metal_ = ramp_lit(c.metal, room_light_);
      wall_ = ramp_lit(c.wall, room_light_);
      wood_ = ramp_lit(c.frame, room_light_);
    } else {
      cloth_ = ramp_of(c.cloth_dark, c.cloth, c.cloth_light);
      second_ = ramp_of(c.frame_low, c.second, c.second);
      metal_ = ramp_of(c.metal_dark, c.metal, c.metal_light);
      wood_ = ramp_of(c.frame_low, c.frame, c.frame);
      wall_ = wood_;
    }
    for (int y = 0; y < 16; ++y)
      for (int x = 0; x < 16; ++x)
        weave_[y * 16 + x] = spec.real ? int8_t(int(scatter(x, y) % 9) - 4 + ((x ^ y) & 1 ? 3 : -3)) : int8_t(0);
    for (int i = 0; i < int(tone_.size()); ++i) tone_[i] = cloth_[std::clamp(i - BESIDE, 0, 255)];
    const bool side = across(spec.way);
    lean_.assign(H(), 0);
    wander_.assign(H(), 0);
    glow_x_.assign(W(), 0);
    glow_y_.assign(H(), 0);
    shade_y_.assign(H(), 255);
    side_.assign(W(), 0);
    const Box &g = at.glass;
    const float soft = spec.mm * (side ? 10 : 4);
    for (int x = 0; x < W(); ++x) glow_x_[x] = uint8_t(255 * smooth(0, soft, std::min(x - g.x, g.right() - x)));
    for (int y = 0; y < H(); ++y) glow_y_[y] = uint8_t(255 * smooth(0, soft, std::min(y - g.y, g.bottom() - y)));
    if (side) {
      const float deep = std::max(6.0f, (at.hem - at.top) / (spec.real ? 5 : 6));
      for (int y = 0; y < H(); ++y) {
        const float t = clamp01((y - at.top) / deep);
        shade_y_[y] = uint8_t(255 * ((spec.real ? 0.70f : 0.66f) + (spec.real ? 0.30f : 0.34f) * smooth(0, 1, t)));
        const float down = clamp01((y - at.top) / std::max(1.0f, at.hem - at.top));
        if (spec.real) wander_[y] = int16_t(65536 * 0.045f * std::sin(down * 3.1f + 0.7f) * down);
      }
    } else {
      const float edge = std::max(3.0f, spec.mm * 1.5f);
      for (int x = 0; x < W(); ++x)
        side_[x] = uint8_t((spec.real ? 20 : 30) *
                           std::exp(-std::max(0.0f, std::min(x - at.run.x, at.run.right() - x)) / edge));
    }
  }

  // ---- the picture behind it ----
  // Whether sky_drawn leaves a pixel the sky of its row: no sun, cloud, hill or road near it (by day and at dusk). The
  // same tests as there, so that a row of plain sky is a pattern of four pixels instead of the sum of every part of it.
  bool sky_plain(float x, float y, const roomy::List<float> &far, const roomy::List<float> &mid,
                 const roomy::List<float> &near, int col) const {
    const Box &g = at.glass;
    if (spec.light == cover_look::NIGHT) return false;
    const float r = std::max(3.0f, g.h * 0.085f), ox = g.x + g.w * 0.64f, oy = g.y + g.h * 0.30f;
    if (std::fabs(x - ox) < r * 3.4f && std::fabs(y - oy) < r * 3.4f) return false;
    auto cloud = [&](float cx, float cy, float k) {
      return std::fabs(x - g.x - g.w * cx) <= 2 * k && std::fabs(y - g.y - g.h * cy) <= 1.6f * k;
    };
    if (cloud(0.36f, 0.30f, g.h * 0.07f) || cloud(0.80f, 0.46f, g.h * 0.05f)) return false;
    if (y - far[col] + 0.5f > 0 || y - mid[col] + 0.5f > 0 || y - near[col] + 0.5f > 0) return false;
    return !road() || (y - g.y - g.h * 0.80f) / (g.h * 0.20f) <= 0;
  }
  // `p`: the sky of its row, high to low.
  Rgb sky_drawn(float x, float y, Rgb p, const roomy::List<float> &far, const roomy::List<float> &mid,
                const roomy::List<float> &near, int col) const {
    const Palette &c = spec.colors;
    const Box &g = at.glass;
    const bool night = spec.light == cover_look::NIGHT;
    // A hill that covers the pixel whole hides what stands behind it: the sky, the sun and the hills further away.
    const float k_far = clamp01(y - far[col] + 0.5f), k_mid = clamp01(y - mid[col] + 0.5f),
                k_near = clamp01(y - near[col] + 0.5f);
    if (k_near >= 1) p = rgb(c.near);
    else if (k_mid >= 1) p = mix(mix(rgb(c.near), rgb(c.far), 0.5f), rgb(c.near), k_near);
    else if (k_far >= 1) p = mix(mix(rgb(c.far), mix(rgb(c.near), rgb(c.far), 0.5f), k_mid), rgb(c.near), k_near);
    if (k_far >= 1 || k_mid >= 1 || k_near >= 1) return on_road(x, y, p);
    const float r = std::max(3.0f, g.h * 0.085f), ox = g.x + g.w * 0.64f, oy = g.y + g.h * (night ? 0.26f : 0.30f);
    const float d = std::fabs(x - ox) < r * 3.4f && std::fabs(y - oy) < r * 3.4f
                        ? std::sqrt((x - ox) * (x - ox) + (y - oy) * (y - oy))
                        : r * 3.4f;
    if (d < r * 3.4f) {
      if (night) {
        p = mix(p, rgb(c.orb), 0.10f * clamp01(r * 1.9f - d + 0.5f));
        const float bite =
            std::sqrt((x - ox - r * 0.45f) * (x - ox - r * 0.45f) + (y - oy + r * 0.25f) * (y - oy + r * 0.25f));
        p = mix(p, rgb(c.orb), clamp01(r - d + 0.5f) * clamp01(bite - r * 0.86f + 0.5f));
      } else {
        for (int i = 4; i > 0; --i) p = mix(p, rgb(c.orb), 0.15f * clamp01(r * (1 + i * 0.55f) - d + 0.5f));
        p = mix(p, rgb(c.orb), clamp01(r - d + 0.5f));
      }
    }
    if (night) {
      static constexpr float star[][2] = {{.08f, .18f}, {.2f, .42f}, {.31f, .14f}, {.43f, .34f}, {.52f, .12f},
                                          {.8f, .4f},   {.9f, .16f}, {.12f, .55f}, {.74f, .12f}};
      const float s = std::max(0.9f, g.h / 130);
      for (const auto &q : star) {
        const float sx = x - g.x - g.w * q[0], sy = y - g.y - g.h * q[1];
        if (std::fabs(sx) < s + 1 && std::fabs(sy) < s + 1)
          p = mix(p, rgb(c.cloud), 0.8f * clamp01(s - std::sqrt(sx * sx + sy * sy) + 0.5f));
      }
    } else {
      auto cloud = [&](float cx, float cy, float k) {
        const float a = x - g.x - g.w * cx, b = y - g.y - g.h * cy;
        if (std::fabs(a) > 2 * k || std::fabs(b) > 1.6f * k) return;
        auto disc = [&](float dx, float dy, float q) {
          return clamp01(q - std::sqrt((a - dx) * (a - dx) + (b - dy) * (b - dy)) + 0.5f);
        };
        const float pill = clamp01(
            0.33f * k -
            std::sqrt(std::pow(std::max(0.0f, std::fabs(a) - 1.2f * k), 2.0f) + (b - 0.08f * k) * (b - 0.08f * k)) +
            0.5f);
        p = mix(p, rgb(c.cloud),
                std::max({disc(-0.8f * k, -0.2f * k, 0.55f * k), disc(0, -0.45f * k, 0.8f * k),
                          disc(0.85f * k, -0.15f * k, 0.6f * k), pill}));
      };
      cloud(0.36f, 0.30f, g.h * 0.07f);
      cloud(0.80f, 0.46f, g.h * 0.05f);
    }
    p = mix(p, rgb(c.far), k_far);
    if (k_mid > 0) p = mix(p, mix(rgb(c.near), rgb(c.far), 0.5f), k_mid);
    p = mix(p, rgb(c.near), k_near);
    return on_road(x, y, p);
  }
  Rgb on_road(float x, float y, Rgb p) const {
    if (!road()) return p;
    const Box &g = at.glass;
    const float along = (y - g.y - g.h * 0.80f) / (g.h * 0.20f);
    if (along > 0)
      p = mix(p, rgb(spec.colors.road), clamp01(g.w * (0.03f + 0.17f * along) - std::fabs(x - g.x - g.w / 2) + 0.5f));
    return p;
  }
  bool road() const { return spec.kind == cover_look::GATE || spec.kind == cover_look::GARAGE; }
  // The garden, out of focus: u, v run 0 to 1 over the glass, `a` is its width by its height.
  Lux garden(float u, float v, float a) const {
    const Palette &c = spec.colors;
    const bool night = spec.light == cover_look::NIGHT, dusk = spec.light == cover_look::DUSK;
    const float x = u * a;
    const Lux low = lux(c.low), orb = lux(c.orb);
    Lux p = blend(lux(c.high), low, std::pow(clamp01(v / 0.68f), night ? 1.3f : 0.85f));
    const float sx = a * 0.62f,
                sy = night  ? 0.22f
                     : dusk ? 0.46f
                            : 0.20f,
                d = std::sqrt((x - sx) * (x - sx) + (v - sy) * (v - sy));
    if (night) {
      p = p + orb * (0.06f * std::exp(-d * 9));
    } else {
      p = p + orb * (0.95f * std::exp(-d * d * 60)) + orb * (0.28f * std::exp(-d * 4.5f));
      if (v < 0.62f)
        p = blend(p, lux(c.cloud),
                  0.72f * smooth(0.47f, 0.74f, clouds(x * 2.3f + 3.1f, v * 6.2f + 1.7f)) * smooth(0.62f, 0.2f, v));
    }
    auto layer = [&](float line, Lux tone, float haze, float blur) {
      p = blend(p, blend(tone, low, haze), smooth(line - blur, line + blur, v));
    };
    const Lux leaf = lux(c.far), lawn = lux(c.near);
    if (v > 0.5f) {
      layer(0.64f + 0.05f * std::sin(x * 2.1f + 0.6f) + 0.02f * std::sin(x * 5.3f), leaf, night ? 0.16f : 0.62f,
            0.012f);
      layer(0.70f + 0.035f * std::sin(x * 2.9f + 2.2f), leaf * 1.1f, night ? 0.07f : 0.36f, 0.014f);
      const float l = (x - a * 0.16f) / 0.13f, r = (x - a * 0.9f) / 0.12f;
      layer(0.74f - 0.085f * clouds(x * 5.5f, 2.0f) - 0.12f * std::exp(-l * l) - 0.07f * std::exp(-r * r),
            leaf * (0.62f + 0.75f * clouds(x * 14, v * 16)), night ? 0 : 0.06f, 0.012f);
      layer(0.845f + 0.012f * std::sin(x * 3),
            lawn * ((0.86f + 0.3f * clouds(x * 9, v * 30)) * (night ? 1 : 1.25f - 0.25f * v)), night ? 0 : 0.06f,
            0.010f);
      if (road() && v > 0.78f) {
        const float half = 0.05f + (v - 0.78f) * 1.5f;
        p = blend(p, lux(c.road), 1 - smooth(half - 0.02f, half + 0.02f, std::fabs(x - a / 2)));
      }
    }
    return p;
  }
  void put(int x, int y, Rgb c) { back_[size_t(y) * W() + x] = pack(c, x, y); }
  void paint_back() {
    using namespace cover_look;
    const int w = W(), h = H();
    const Box &f = at.frame, &g = at.glass;
    const float m = spec.mm;
    const Rgb ground = rgb(spec.ground);
    // The wall, or the card.
    for (int y = 0; y < h; ++y) {
      uint16_t *row = back_ + size_t(y) * w;
      if (!spec.real) {
        std::fill(row, row + w, bare(ground));
        continue;
      }
      const int base = int(LIT * (0.99f - 0.13f * y / h));
      for (int x = 0; x < w; ++x) {
        const float out = std::max({f.x - x, x - f.right(), f.y - y, y - f.bottom()});
        const int near = out > 0 && out < m * 5 ? int(40 * std::exp(-out / (m * 1.2f))) : 0;
        row[x] = wall_[std::clamp(base - near + int(scatter(x, y) % 7) - 3 + dither(x, y), 0, 255)];
      }
    }
    if (!spec.real && spec.kind != GATE) {
      // The window stands a little off the card: a soft shade around it.
      const float soft = std::max(2.0f, m * 0.9f);
      for (int y = std::max(0, int(f.y - 3 * soft)); y < std::min<int>(h, f.bottom() + 3 * soft); ++y)
        for (int x = std::max(0, int(f.x - 3 * soft)); x < std::min<int>(w, f.right() + 3 * soft); ++x) {
          if (x >= f.x && x <= f.right() && y >= f.y && y - 1 <= f.bottom()) {
            x = std::max(x, int(f.right()));
            continue;
          }  // under the window: no shade
          const float dx = std::max({f.x - x, x - f.right(), 0.0f}), dy = std::max({f.y - y, y - 1 - f.bottom(), 0.0f}),
                      d = std::sqrt(dx * dx + dy * dy);
          if (d > 0) put(x, y, mix(ground, rgb(spec.colors.frame_low), 0.55f * std::exp(-d / soft)));
        }
    }
    lap(2);
    // The frame: lit at the top and the left, in its own shade where it faces the room.
    const int fx0 = std::max(0, int(std::lround(f.x))), fx1 = std::min(w, int(std::lround(f.right()))),
              fy0 = std::max(0, int(std::lround(f.y))), fy1 = std::min(h, int(std::lround(f.bottom())));
    // The view below covers all of the glass: the frame is not worked out under it.
    const int gx0 = std::max(0, int(std::lround(g.x))), gx1 = std::min(w, int(std::lround(g.right()))),
              gy0 = std::max(0, int(std::lround(g.y))), gy1 = std::min(h, int(std::lround(g.bottom())));
    const int gw = gx1 - gx0, gh = gy1 - gy0;
    const bool viewed = gw > 1 && gh > 1;
    for (int y = fy0; y < fy1 && at.sash > 0; ++y)
      for (int x = fx0; x < fx1; ++x) {
        if (viewed && y >= gy0 && y < gy1 && x >= gx0 && x < gx1) {
          x = gx1 - 1;
          continue;
        }
        const float edge = std::min({x + 0.5f - f.x, f.right() - x - 0.5f, y + 0.5f - f.y, f.bottom() - y - 0.5f});
        int l = spec.real ? int(LIT * (edge < 1.2f ? 1.06f : 0.96f)) : 128;
        if (edge > at.sash * 0.45f) {  // the reveal, facing the light
          const bool below = f.bottom() - y <= at.sash, left = x - f.x <= at.sash;
          l = spec.real ? int(LIT * (0.80f + day_ * (below ? 0.40f : left ? 0.24f : 0.12f))) : below ? 128 : 96;
        }
        back_[size_t(y) * w + x] = wood_[std::clamp(l + dither(x, y), 0, 255)];
      }
    // The view.
    lap(3);
    if (viewed) {
      if (spec.real) {
        // Out of focus, so worked out on a coarse net and drawn between its knots.
        const int step = std::max(3, gh / 56), nx = gw / step + 2, ny = gh / step + 2;
        roomy::List<Rgb> net(size_t(nx) * ny);
        for (int j = 0; j < ny; ++j)
          for (int i = 0; i < nx; ++i)
            net[size_t(j) * nx + i] = seen(garden(float(i * step) / gw, float(j * step) / gh, float(gw) / gh));
        rows(gh, [&](int first, int every) {
          for (int y = first; y < gh; y += every)
            for (int x = 0; x < gw; ++x) {
              const int i = x / step, j = y / step;
              const int fx = (x - i * step) * 256 / step, fy = (y - j * step) * 256 / step;
              const Rgb *a = &net[size_t(j) * nx + i], *b = a + nx;
              auto lerp = [&](uint8_t Rgb::*c) {
                const int t = a[0].*c * (256 - fx) + a[1].*c * fx, u = b[0].*c * (256 - fx) + b[1].*c * fx;
                return uint8_t((t * (256 - fy) + u * fy) >> 16);
              };
              put(gx0 + x, gy0 + y, {lerp(&Rgb::r), lerp(&Rgb::g), lerp(&Rgb::b)});
            }
        });
        // The moon, windows far away and the stars are sharp: a net this coarse would lose them.
        if (spec.light == NIGHT) {
          const float a = float(gw) / gh;
          auto spot = [&](float cx, float cy, float r, Rgb c, float soft, float strength) {
            for (int y = std::max(0, int((cy - r) * gh) - 2); y < std::min(gh, int((cy + r) * gh) + 3); ++y)
              for (int x = std::max(0, int((cx - r) * gh) - 2); x < std::min(gw, int((cx + r) * gh) + 3); ++x) {
                const float dx = x + 0.5f - cx * gh, dy = y + 0.5f - cy * gh,
                            on = strength * clamp01((r * gh - std::sqrt(dx * dx + dy * dy)) / soft + 0.5f);
                if (on > 0) {
                  auto &p = back_[size_t(gy0 + y) * w + gx0 + x];
                  p = over(bare(c), p, uint32_t(on * 32));
                }
              }
          };
          spot(a * 0.62f, 0.22f, 0.055f, rgb(spec.colors.orb), 1, 1);
          for (int i = 0; i < 9; ++i) {
            auto part = [&](int k) { return (scatter(i, k) & 0xFFFF) / 65535.0f; };
            spot(a * (0.06f + 0.9f * part(7)), 0.72f + 0.09f * part(9), 0.008f + 0.008f * part(3),
                 rgb(spec.colors.lamp), std::max(1.0f, gh * 0.006f), 0.9f);
          }
        }
        if (spec.light == NIGHT)
          for (int i = 0; i < 34; ++i) {
            auto part = [&](int k) { return (scatter(i, k) & 0xFFFF) / 65535.0f; };
            const int sx = gx0 + int(gw * part(21)), sy = gy0 + int(gh * 0.5f * std::pow(part(22), 1.3f));
            if (sx < gx1 && sy < gy1)
              back_[size_t(sy) * w + sx] = over(0xFFFF, back_[size_t(sy) * w + sx], 10 + int(20 * part(24)));
          }
      } else {
        roomy::List<float> far(gw), mid(gw), near(gw);
        const float R = g.w * 0.95f;
        auto hill = [&](float cx, float top, float r, float x) {
          const float dx = x - g.x - g.w * cx;
          return g.y + g.h * top + r - std::sqrt(std::max(0.0f, r * r - dx * dx));
        };
        for (int x = 0; x < gw; ++x) {
          const float at_x = gx0 + x + 0.5f;
          far[x] = hill(0.22f, 0.66f, R, at_x);
          mid[x] = hill(0.86f, 0.70f, R * 0.8f, at_x);
          near[x] = hill(0.45f, 0.82f, R * 1.5f, at_x);
        }
        rows(gh, [&](int first, int every) {
          for (int y = first; y < gh; y += every) {
            const Rgb sky = mix(rgb(spec.colors.high), rgb(spec.colors.low), (gy0 + y + 0.5f - g.y) / g.h);
            const uint16_t plain[4] = {pack(sky, 0, gy0 + y), pack(sky, 1, gy0 + y), pack(sky, 2, gy0 + y),
                                       pack(sky, 3, gy0 + y)};
            uint16_t *row = back_ + size_t(gy0 + y) * w;
            for (int x = 0; x < gw; ++x) {
              const float px = gx0 + x + 0.5f, py = gy0 + y + 0.5f;
              row[gx0 + x] = sky_plain(px, py, far, mid, near, x)
                                 ? plain[(gx0 + x) & 3]
                                 : pack(sky_drawn(px, py, sky, far, mid, near, x), gx0 + x, gy0 + y);
            }
          }
        });
      }
      // The bars between the panes, and the glass's own shade at its top and left.
      const int bar = std::max(2, int(std::lround(at.sash * (spec.real ? 1.05f : 0.9f))));
      for (int i = 1; i < at.panes; ++i) {
        const int bx = gx0 + gw * i / at.panes - bar / 2;
        for (int y = gy0; y < gy1; ++y)
          for (int x = std::max(bx, gx0); x < std::min(bx + bar, gx1); ++x)
            back_[size_t(y) * w + x] =
                wood_[std::clamp((spec.real          ? int(LIT * (x - bx < bar / 2 ? 0.86f : 0.86f + 0.24f * day_))
                                  : x - bx < bar - 1 ? 128
                                                     : 40) +
                                     dither(x, y),
                                 0, 255)];
      }
      const int deep = std::max(1, int(m * (spec.real ? 0.8f : 0.3f)));
      for (int k = 0; k < deep; ++k) {
        const uint32_t keep = 64 - uint32_t(16 * (deep - k) / deep);
        if (gy0 + k < gy1)
          for (int x = gx0; x < gx1; ++x) {
            auto &p = back_[size_t(gy0 + k) * w + x];
            p = dim(p, keep, x, k);
          }
        if (gx0 + k < gx1)
          for (int y = gy0; y < gy1; ++y) {
            auto &p = back_[size_t(y) * w + gx0 + k];
            p = dim(p, keep, k, y);
          }
      }
    }
    lap(4);
    if (spec.slats) return;
    // The sill.
    if (at.sill > 0) {
      const int sy = int(std::lround(f.bottom() - at.sill * 0.4f)), x0 = std::max(0, int(f.x - m * 0.9f)),
                x1 = std::min(w, int(f.right() + m * 0.9f));
      for (int y = sy; y < std::min<int>(h, sy + int(at.sill)); ++y)
        for (int x = x0; x < x1; ++x) {
          const bool top = y - sy < at.sill * 0.5f;
          back_[size_t(y) * w + x] = wood_[std::clamp((spec.real ? int(LIT * (top ? 0.98f + 0.26f * day_ : 0.74f))
                                                       : top     ? 128
                                                                 : 50) +
                                                          dither(x, y),
                                                      0, 255)];
        }
    }
    // The rod with its two ends, or the cassette.
    if (!see_through(spec.kind)) {
      const Box &r = at.rail;
      const bool rod = across(spec.way);
      const float ball = rod ? r.h * (spec.real ? 1.0f : 0.85f) : 0;
      for (int y = std::max(0, int(r.y - ball)); y < std::min<int>(h, r.bottom() + ball + 1); ++y)
        for (int x = 0; x < w; ++x) {
          const float py = y + 0.5f, px = x + 0.5f, round = r.h / 2;
          const float ex = std::max({r.x + round - px, px - r.right() + round, 0.0f}), ey = py - r.y - r.h / 2;
          const float on =
              rod ? clamp01(std::min(px - r.x, r.right() - px) + 0.5f) * clamp01(r.h / 2 - std::fabs(ey) + 0.5f)
                  : clamp01(round - std::sqrt(ex * ex + ey * ey) + 0.5f);
          if (on > 0) tube(x, y, (py - r.y) / r.h, on);
          for (int s = 0; s < 2 && rod; ++s) {
            const float dx = px - (s ? r.right() : r.x), d = std::sqrt(dx * dx + ey * ey);
            if (d < ball + 1) tube(x, y, clamp01((ey + ball) / (2 * ball)), clamp01(ball - d + 0.5f));
          }
        }
    }
  }
  // A round bar's light at `t` from its top to its bottom, laid over the back with strength `on`.
  static int tube_light(float t, bool real) {
    if (real)
      return int(LIT * (0.42f + 0.62f * std::sin(clamp01(t * 0.9f + 0.12f) * PI) +
                        0.34f * std::exp(-std::pow((t - 0.30f) / 0.12f, 2.0f))));
    return int(255 * clamp01(1.05f - 1.15f * std::fabs(t - 0.28f)));
  }
  void tube(int x, int y, float t, float on) {
    auto &p = back_[size_t(y) * W() + x];
    const bool cloth_bar = !cover_look::across(spec.way) && !spec.real;
    p = over((cloth_bar ? cloth_ : metal_)[std::clamp(tube_light(t, spec.real) + dither(x, y), 0, 255)], p,
             uint32_t(on * 32 + 0.5f));
  }
  // The corners of the picture take the card's colour, so it needs no mask when it is drawn.
  void corners(const Into &out) const {
    const int r = std::min({spec.radius, W() / 2, H() / 2});
    if (!spec.real || r < 2) return;
    const uint16_t ground = bare(rgb(spec.ground));
    for (int y = 0; y < r; ++y) {
      const float dy = r - y - 0.5f, reach = r - std::sqrt(std::max(0.0f, float(r) * r - dy * dy));
      const int whole = int(reach);
      const uint32_t part = uint32_t((reach - whole) * 32);
      for (const int at_y : {y, H() - 1 - y}) {
        if (at_y < out.y0 || at_y >= out.y1) continue;
        const auto row = out.row(at_y);
        auto put = [&](int x, uint32_t k) {
          if (x >= out.x0 && x < out.x1) row[x] = over(ground, row[x], k);
        };
        for (int x = 0; x < whole; ++x) {
          put(x, 32);
          put(W() - 1 - x, 32);
        }
        put(whole, part);
        put(W() - 1 - whole, part);
      }
    }
  }

  // ---- a moment ----
  float gloom_ = 1;  // how bright the room still is, of what it is with the window open
  // What stands behind the cover, dimmed with the room, but for what the cover hides whole (hidden()).
  void under(const Into &out, float covered, const Moment &now) {
    gloom_ = gloom(spec, covered, now.tilt);
    const uint32_t keep = dimmed(gloom_);
    const int gx0 = std::max(0, int(std::lround(at.glass.x))), gx1 = std::min(W(), int(std::lround(at.glass.right())));
    const int gy0 = std::max(0, int(std::lround(at.glass.y))), gy1 = std::min(H(), int(std::lround(at.glass.bottom())));
    const Hidden hide = hidden(covered);
    for (int y = out.y0; y < out.y1; ++y) {
      const uint16_t *from = back_ + size_t(y) * W();
      const auto row = out.row(y);
      const bool pane = y >= gy0 && y < gy1 && gx1 > gx0;
      auto copy = [&](int a, int b) {
        if (a < b) std::memcpy(&row[a], from + a, size_t(b - a) * 2);
      };
      auto shade = [&](int a, int b) {
        for (int x = a; x < b; ++x) row[x] = dim(from[x], keep, x, y);
      };
      auto part = [&](int a, int b) {
        a = std::max(a, out.x0);
        b = std::min(b, out.x1);
        if (a >= b) return;
        if (keep >= 64) {
          copy(a, b);
          return;
        }
        if (!pane) {
          shade(a, b);
          return;
        }
        shade(a, std::min(b, gx0));
        copy(std::max(a, gx0), std::min(b, gx1));
        shade(std::max(a, gx1), b);
      };
      int x = 0;
      if (y >= hide.y0 && y < hide.y1)
        for (int n = 0; n < hide.count; ++n) {
          part(x, hide.from[n]);
          x = hide.to[n];
        }
      part(x, W());
    }
  }
  // The part of the picture no pixel of the view shows through: the cloth of a curtain, a shade, a shutter or a door.
  struct Hidden {
    int y0 = 0, y1 = 0, count = 0, from[2]{}, to[2]{};
  };
  Hidden hidden(float covered) const {
    Hidden h;
    if (spec.kind == cover_look::CASEMENT) return h;
    if (cover_look::across(spec.way)) {
      if (spec.kind == cover_look::GATE) return h;
      const int least =
          std::max(16, int((at.gathered + std::fabs(at.track.shut - at.track.open) * covered) * 16) + least_lean_) >> 4;
      h.y0 = std::max(0, int(at.top));
      h.y1 = std::min(H(), full_rows_to());
      auto add = [&](int a, int b) {
        a = std::max(a, h.count ? h.to[h.count - 1] : 0);
        b = std::min(b, W());
        if (a < b) {
          h.from[h.count] = a;
          h.to[h.count++] = b;
        }
      };
      if (spec.way != cover_look::RIGHT) add(hangs_from(false), hangs_from(false) + least);
      if (spec.way != cover_look::LEFT) add(hangs_from(true) - least, hangs_from(true));
      return h;
    }
    if (spec.slats || spec.kind == cover_look::BLIND || spec.kind == cover_look::AWNING) return h;
    const Fall f = fall(covered);
    const int start =
        spec.way == cover_look::UP ? int(std::lround(at.run.bottom())) - f.body : int(std::lround(at.run.y));
    h.y0 = std::max(0, start);
    h.y1 = std::min(H(), start + f.body);
    h.from[0] = std::max(0, int(std::lround(at.run.x)));
    h.to[0] = std::min(W(), int(std::lround(at.run.right())));
    h.count = h.from[0] < h.to[0] ? 1 : 0;
    return h;
  }
  // What falls: how many rows of it there are, the last of which are its bar.
  struct Fall {
    float high;
    int rows, bar, body;
  };
  Fall fall(float covered) const {
    using namespace cover_look;
    const float edge = at.track.edge(covered);  // the middle of the bar
    const float ph = spec.slats       ? at.run.h
                     : spec.way == UP ? at.run.bottom() - edge + at.bar / 2
                                      : edge + at.bar / 2 - at.run.y;
    const int rows = int(std::ceil(ph)), bar = spec.slats ? 0 : std::max(2, int(std::lround(at.bar)));
    return {ph, rows, bar, std::max(0, rows - (spec.kind == AWNING ? 0 : bar))};
  }
  int full_rows_to() const { return int(std::floor(at.hem - 1 - spec.mm * 2)); }  // above it no wave of the hem cuts in
  // How far the free edge of a curtain swings at every row (ha: shapes/curtain.ts): its hem drags behind a moving
  // cloth and swings out after it. A gate and a sash are stiff.
  void sway(const Moment &now) {
    const bool moves = std::fabs(now.velocity) > 0.02f && !see_through(spec.kind);
    if (!moves && !swinging_) return;
    swinging_ = moves;
    least_lean_ = 0;
    const float unit = (at.hem - at.top) / 180, v = std::clamp(now.velocity, -1.5f, 1.5f);
    const float swing = std::min(4.8f, std::fabs(v) * 2.6f);
    for (int y = 0; y < H(); ++y) {
      const float t = clamp01((y - at.top) / std::max(1.0f, at.hem - at.top));
      const float off = moves ? v * 4.6f * t * std::sqrt(t) +
                                    swing * std::sin(t * PI * 1.2f + now.phase) * t * 1.4f * std::sqrt(std::sqrt(t))
                              : 0;
      lean_[y] = int16_t(std::lround(off * unit * 16));
      least_lean_ = std::min<int>(least_lean_, lean_[y]);
    }
  }
  // The folds of one half at this width: where each column stands in its fold, and how a fold is lit. Gathered, they
  // are deeper.
  void folds(float reach, float covered) {
    const int n = int(std::ceil(reach)) + 1, f = at.folds;
    phase_.resize(size_t(std::max(1, n)));
    for (int x = 0; x < n; ++x) {
      const float s = (x + 0.5f) / reach;
      phase_[x] = uint16_t(int64_t((s * f + 0.15f * std::sin(s * 2 * PI * 1.5f)) * 65536));
    }
    const float tight = clamp01(1.25f - covered * 0.55f),
                deep = spec.real ? 0.22f + 0.14f * tight : 0.42f + 0.06f * tight;
    const float hang = (spec.real ? 0.42f : 0.40f) * spec.mm * std::min(1.0f, reach / f / (spec.mm * 4));
    for (int i = 0; i < 256; ++i) {
      const float p = 2 * PI * i / 256, wave = std::cos(p - 2.4f), half = std::cos(2 * p + 1.1f);
      float l;
      if (spec.real) {
        l = 1 - deep + deep * (wave * 0.86f + half * 0.20f) + 0.04f;
        const float valley = std::max(0.0f, -wave);
        l = LIT * l * (1 - 0.13f * valley * valley);
      } else {
        l = 128 + 127 * deep * 2 * wave;
      }
      fold_[i] = uint8_t(std::clamp(int(l), 0, 255));
      wave_[i] = int16_t(16 * hang * (wave - 1));  // the bottom of a fold hangs to the hem, its valley higher
    }
  }
  // Where a half hangs from, and how wide its cloth is in a row, in sixteenths of a pixel.
  int hangs_from(bool mirror) const { return int(std::lround(mirror ? at.left + at.width : at.left)); }
  int wide16(float reach, int y) const { return std::max(16, int(reach * 16) + lean_[y]); }
  // The shade a half throws on what is beside it, from the very column its cloth ends in.
  void cast(const Into &out, float reach, bool mirror) {
    const int from = hangs_from(mirror);
    const int far = std::max(3, int(spec.mm * (spec.real ? 5 : 3)));
    const int top = std::max(0, int(at.rail.bottom())), end = std::min(H(), int(at.hem)),
              fade = std::max(2, int(spec.mm * 4));
    std::array<float, 96> deep;  // the shade by its distance from the edge
    const int wide = std::min<int>(far, int(deep.size()));
    for (int k = 0; k < wide; ++k) deep[k] = (spec.real ? 22 : 20) * float(far - k) * (far - k) / (far * far);
    const int left = spec.real ? out.x0 : std::max(out.x0, int(std::ceil(at.frame.x))),
              right = spec.real ? out.x1 : std::min(out.x1, int(std::ceil(at.frame.right())));
    for (int y = std::max(top, out.y0); y < std::min(end, out.y1); ++y) {
      if (!spec.real && (y < at.frame.y || y >= at.frame.bottom())) continue;
      const int near = std::min(end - y, y - top + 1), past = wide16(reach, y) >> 4;
      const auto row = out.row(y);
      for (int k = 0; k < wide; ++k) {
        const int x = mirror ? from - 1 - past - k : from + past + k;
        if (x < left || x >= right) continue;
        row[x] = dim(row[x], 64 - uint32_t(near < fade ? deep[k] * near / fade : deep[k]), x, y);
      }
    }
  }
  void cloth(const Into &out, float reach, bool mirror, bool quick) {
    const int y0 = std::max(out.y0, int(at.top)), y1 = std::min(out.y1, int(std::ceil(at.hem)));
    const int gleam = int(spec.real ? day_ * 46 : 0), lip = std::max(1, int(spec.mm * 0.4f)), room = int(256 * gloom_);
    const int band = spec.real ? std::max(3, int(spec.mm * 5)) : std::max(2, int(spec.mm * 2)),
              hem_row = int(at.hem) - band;
    const int from = hangs_from(mirror), last = int(phase_.size()) - 1, lowest = full_rows_to(), step = mirror ? -1 : 1;
    // The columns of this part, counted from where the cloth hangs.
    const int first = std::max(0, mirror ? from - out.x1 : out.x0 - from), end = mirror ? from - out.x0 : out.x1 - from;
    int block = -1, made = 0;  // the four rows run_ stands for, and the column it was worked out to
    for (int y = y0; y < y1; ++y) {
      const auto row = out.row(y);
      const int wide = wide16(reach, y), whole = wide >> 4;
      const uint32_t part = uint32_t(wide & 15) * 2;
      const int q = quick ? y & ~3 : y;  // the row its folds are worked out for
      const uint32_t pull =
          uint32_t(reach * 16 * 65536 / wide16(reach, q));  // the cloth swings with its edge: columns stretch
      const int shade = shade_y_[q] * room >> 8, drift = wander_[q], glow = glow_y_[q] * gleam >> 8;
      const int line = y == hem_row ? (spec.real ? -14 : -26) : y > hem_row ? (spec.real ? -4 : 0) : 0;
      const bool hemmed = y >= lowest;
      const int below = int(at.hem * 16) - y * 16;
      int grain[16];  // the threads, the glass's missing bits and the hem's seam: the same every sixteen columns
      for (int i = 0; i < 16; ++i) grain[i] = line + weave_[(y & 15) * 16 + i] + dither(i, y);
      auto light = [&](int c, int x) {
        const uint8_t ph = uint8_t((phase_[std::min(last, int(c * pull >> 16))] + drift) >> 8);
        return std::pair<int, uint8_t>{(fold_[ph] * shade >> 8) + (glow_x_[x] * glow >> 8) + grain[x & 15], ph};
      };
      // The run in the middle: whole pixels of cloth, most of every frame.
      int c = first;
      const int plain = hemmed ? c : std::min({end, whole - lip, int((uint32_t(last) << 16) / pull)});
      if (c < plain) {
        const uint16_t *phase = phase_.data();
        const uint8_t *lit = glow_x_.data(), *fold = fold_.data();
        const uint16_t *tone = &cloth_[0];
        uint32_t col = uint32_t(c) * pull;
        int x = mirror ? from - 1 - c : from + c;
        uint16_t *to = &row[x];
        if (quick) {
          if (block != y >> 2 || made < plain) {
            block = y >> 2;
            made = plain;
            if (int(run_.size()) < plain) run_.resize(size_t(plain));
            for (int k = c, at_x = x; k < plain; ++k, col += pull, at_x += step) {
              const uint8_t ph = uint8_t((phase[col >> 16] + drift) >> 8);
              run_[k] = uint8_t(std::min(255, (fold[ph] * shade >> 8) + (lit[at_x] * glow >> 8)));
            }
          }
          const uint8_t *run = run_.data();
          int16_t thread[16];
          for (int i = 0; i < 16; ++i)
            thread[i] = int16_t(std::clamp(grain[(x + i * step) & 15], -BESIDE, BESIDE - 1) + BESIDE);
          for (int i = 0; c < plain; ++c, i = (i + 1) & 15, to += step) *to = tone_[run[c] + thread[i]];
        }
        for (; c < plain; ++c, col += pull, x += step, to += step) {
          const uint8_t ph = uint8_t((phase[col >> 16] + drift) >> 8);
          const int l = (fold[ph] * shade >> 8) + (lit[x] * glow >> 8) + grain[x & 15];
          *to = tone[l < 0 ? 0 : l > 255 ? 255 : l];
        }
      }
      for (; c <= whole && c < end; ++c) {
        const int x = mirror ? from - 1 - c : from + c;
        auto [l, ph] = light(c, x);
        if (whole - c <= lip) l += spec.real ? 12 : 60;
        const uint16_t color = cloth_[std::clamp(l, 0, 255)];
        uint32_t on = c == whole ? part : 32;
        if (hemmed) {
          const int left = below + wave_[ph];  // sixteenths of a pixel of cloth under the top of this row
          if (left <= 0) continue;
          if (left < 16) on = on * uint32_t(left) >> 4;
        }
        if (on >= 32) row[x] = color;
        else if (on) row[x] = over(color, row[x], on);
      }
    }
  }
  // A gate's half: boards with a pointed or a round top on two rails, and a post at its free end. It does not fold:
  // what slides out of sight is out of sight.
  void leaf(const Into &out, float reach, bool mirror) {
    const float half = spec.way == cover_look::SIDES ? at.width / 2 : at.width,
                pitch = std::max(5.0f, spec.mm * (spec.real ? 4.2f : 3.6f)), board = pitch * (spec.real ? 0.68f : 0.5f);
    const float high = at.hem - at.top;
    const int y0 = std::max(out.y0, int(at.top - spec.mm * 2)), y1 = std::min(out.y1, int(at.hem));
    const float rail = std::max(3.0f, spec.mm * 1.8f), r1 = at.top + high * 0.16f, r2 = at.top + high * 0.76f,
                post = std::max(3.0f, spec.mm * 1.7f);
    for (int c = 0; c < int(reach); ++c) {
      const int x = mirror ? int(at.left + at.width) - 1 - c : int(at.left) + c;
      if (x < out.x0 || x >= out.x1) continue;
      const float along = half - reach + c + 0.5f, k = std::fmod(along, pitch), off = std::fabs(k - board / 2);
      const bool end = reach - c <= post;
      const float tip =
          end ? at.top - spec.mm * 1.6f
              : at.top +
                    (spec.real ? off * 0.6f : board / 2 - std::sqrt(std::max(0.0f, board * board / 4 - off * off)));
      const int grain = spec.real ? int(24 * (clouds(along * 0.5f, 3.7f) - 0.5f)) : 0;
      for (int y = y0; y < y1; ++y) {
        const bool on_rail = !end && ((y >= r1 && y < r1 + rail) || (y >= r2 && y < r2 + rail));
        const float on = end         ? clamp01(y + 0.5f - tip + 0.5f)
                         : k < board ? clamp01(board / 2 - off + 0.5f) * clamp01(y + 0.5f - tip + 0.5f)
                                     : 0;
        if (on <= 0 && !on_rail) continue;
        int l = end      ? 84 + int(60 * std::sin(PI * clamp01((reach - c) / post)))
                : on > 0 ? (spec.real ? 128 : 150) - int(60 * clamp01((k - board * 0.55f) / board))
                         : 88;
        if (end && spec.real) l -= 20;
        l += grain + (spec.real ? int(scatter(x, y >> 3) % 9) - 4 : 0) + dither(x, y);
        auto &p = out.at(x, y);
        p = over(cloth_[std::clamp(l, 0, 255)], p, on_rail && on < 1 ? 32 : uint32_t(on * 32));
      }
    }
  }
  // A window's sash on its hinges, seen from the room: shut it fills the opening, and as it swings out its free side
  // comes nearer to the hinges and, further away, grows smaller. Its glass is a little tinted and has a gleam, so the
  // open air beside it is the brighter of the two. `far`: it hangs at the right or at the bottom.
  void sash(const Into &out, float covered, bool far) {
    const Box &o = at.glass;
    const bool lies = cover_look::across(spec.way), night = spec.light == cover_look::NIGHT;
    const float start = lies  ? (far ? o.right() : o.x)
                        : far ? o.bottom()
                              : o.y,
                full = (lies ? o.w : o.h) * (spec.way == cover_look::SIDES ? 0.5f : 1.0f) - at.gap,
                seen = WIDE_OPEN + (1 - WIDE_OPEN) * covered, len = full * seen,
                deep = std::sqrt(std::max(0.0f, 1 - seen * seen)), half = (lies ? o.h : o.w) / 2,
                middle = (lies ? o.y : o.x) + half;
    const float rail = std::max(2.0f, at.bar * (0.35f + 0.65f * seen)), lip = std::max(1.0f, at.bar * 0.45f * deep);
    const float slant = 0.9f / std::max(1.0f, half - at.bar);  // of the gleam, by a pixel off the middle
    const uint32_t tint = uint32_t((spec.real ? 2 : 3) + 2 * deep), gleam = uint32_t((night ? 3 : 7) + 5 * deep);
    const uint16_t white = bare(rgb(spec.colors.cloud));
    const int turned = int(18 * deep), lit = (spec.real ? int(LIT * 0.96f) : 150) - turned,
              dark = (spec.real ? int(LIT * 0.62f) : 40) - turned, under = spec.real ? 70 : 24;
    // Everything that depends on how far a line of it lies from the hinges alone, worked out once a line.
    lines_.resize(size_t(len + lip) + 3);
    const int first = int(std::floor(start)), n = int(lines_.size());
    for (int i = 0; i < n; ++i) {
      const float along = far ? start - (first - i + 0.5f) : first + i + 0.5f - start, t = clamp01(along / len);
      lines_[i] = {along < 0 ? 0 : clamp01(len + lip - along + 0.5f),
                   half * (1 - SMALLER * deep * t),
                   at.bar * (1 - SMALLER * deep * t),
                   std::min(along - rail, len - along - rail),
                   std::min(along, len - along),
                   (1 - t) * 1.1f - 0.35f};
    }
    const int x0 = std::max(out.x0, int(o.x)), x1 = std::min(out.x1, int(std::ceil(o.right()))),
              y0 = std::max(out.y0, int(o.y)), y1 = std::min(out.y1, int(std::ceil(o.bottom())));
    for (int y = y0; y < y1; ++y) {
      const auto row = out.row(y);
      for (int x = x0; x < x1; ++x) {
        const int i = far ? first - (lies ? x : y) : (lies ? x : y) - first;
        if (i < 0 || i >= n) continue;
        const Line &l = lines_[i];
        const float off = (lies ? y : x) + 0.5f - middle, in = l.wide - std::fabs(off);
        uint16_t &p = row[x];
        // Two bands of light across the pane, which lean over with it.
        const float band = off * slant + l.gleam;
        const bool gleams = band > 0 && band < 0.43f && (band < 0.26f || band > 0.34f);
        if (l.inner >= 1.5f && in - l.stile >= 1.5f) {  // the bare pane, most of a sash
          const uint16_t color = over(white, dim(p, 60, x, y), tint);
          p = gleams ? over(white, color, gleam) : color;
          continue;
        }
        const float on = l.on * clamp01(in + 0.5f);
        if (on <= 0) continue;
        if (l.end < 0) {  // the thickness of its free side
          p = over(cloth_[under + dither(x, y)], p, uint32_t(on * 32));
          continue;
        }
        const float inner = std::min(in - l.stile, l.inner), wood = clamp01(0.5f - inner);
        uint16_t color = p;
        if (wood < 1) {
          color = over(white, dim(p, 60, x, y), tint);
          if (gleams) color = over(white, color, gleam);
          if (inner < 1.5f) color = dim(color, 44, x, y);  // the rebate the pane lies in
        }
        if (wood > 0) {
          // A line of shade where it meets the frame, and beside that an edge that catches the light.
          const float rim = std::min(in, l.end);
          const int light = (rim < 1   ? dark
                             : rim < 2 ? lit + 14
                                       : lit) +
                            (spec.real ? int(scatter(x, y) % 7) - 3 : 0) + dither(x, y);
          const uint16_t tone = cloth_[std::clamp(light, 0, 255)];
          color = wood >= 1 ? tone : over(tone, color, uint32_t(wood * 32));
        }
        p = on >= 1 ? color : over(color, p, uint32_t(on * 32));
      }
    }
  }
  // What comes from above (or from below): a shade, slats, boards, a garage door or an awning, and its bottom bar.
  void falls(const Into &out, float covered, float tilt) {
    using namespace cover_look;
    const Box &r = at.run;
    const bool up = spec.way == UP;
    const auto [ph, rows, bar, body] = fall(covered);
    const int x0 = std::max(0, int(std::lround(r.x))), x1 = std::min(W(), int(std::lround(r.right()))), w = x1 - x0;
    const int a = std::max(x0, out.x0), b = std::min(x1, out.x1);  // of them, the columns asked for
    auto outside = [&](int y) { return y < out.y0 || y >= out.y1; };
    const int room = int(256 * gloom_), glow_all = int(spec.real ? day_ * 62 : 0);
    auto row_of = [&](int from_top) {
      return up ? int(std::lround(r.bottom())) - 1 - from_top : int(std::lround(r.y)) + from_top;
    };
    // The shade under the edge.
    if (spec.kind != AWNING && !spec.slats) {
      const int far = std::max(3, int(spec.mm * (spec.real ? 5 : 3)));
      for (int k = 0; k < far; ++k) {
        const int y = row_of(rows + k);
        if (outside(y) || (!spec.real && (y < at.frame.y || y >= at.frame.bottom()))) continue;
        const uint32_t keep = 64 - uint32_t((spec.real ? 22 : 18) * (far - k) * (far - k) / (far * far));
        const auto row = out.row(y);
        for (int x = a; x < b; ++x) row[x] = dim(row[x], keep, x, y);
      }
    }
    const float top_shade = std::max(4.0f, r.h / 10);
    auto shaded = [&](int k) {
      return (spec.real ? 0.74f : 0.70f) + (spec.real ? 0.26f : 0.30f) * smooth(0, top_shade, float(k));
    };
    if (spec.kind == BLIND) {
      slats(body, tilt);
      const int c1 = x0 + w * 17 / 100, c2 = x0 + w * 83 / 100,
                cord = std::max(1, int(spec.mm * (spec.real ? 0.6f : 0.25f)));
      for (int k = 0; k < body; ++k) {
        const int y = row_of(k);
        if (outside(y)) continue;
        const auto row = out.row(y);
        const uint32_t on = slat_[k];
        const int base = int(light_[k] * shaded(k)) * room >> 8, glow = glow_y_[y] * (glow_all * 2 / 5) >> 8;
        if (on)
          for (int x = a; x < b; ++x) {
            const uint16_t color =
                cloth_[std::clamp(base - side_[x] / 2 + (glow_x_[x] * glow >> 8) +
                                      (spec.real ? int8_t(weave_[(x >> 3 & 15) * 16 + 5]) >> 1 : 0) + dither(x, y),
                                  0, 255)];
            row[x] = on >= 32 ? color : over(color, row[x], on);
          }
        for (const int c : {c1, c2})
          for (int x = std::max(c, out.x0); x < std::min(c + cord, out.x1); ++x)
            row[x] = over(cloth_[spec.real ? 96 : 20], row[x], spec.real ? 30 : 20);
      }
    } else {
      const int n =
          std::clamp(int(w / std::max(6.0f, spec.mm * (spec.real ? 8 : 6))) | 1, 7, 15);  // an awning's stripes
      const float pitch = spec.kind == GARAGE ? r.h / 5 : std::max(5.0f, spec.mm * (spec.real ? 4 : 3.2f));
      const float stripe = float(w) / n, quarter = w / 4.0f;
      for (int k = 0; k < body; ++k) {
        const int y = row_of(k);
        if (outside(y)) continue;
        const auto row = out.row(y);
        const float from = ph - bar - k - 0.5f;  // from the free edge, so the pattern travels along
        const uint8_t *threads = reinterpret_cast<const uint8_t *>(&weave_[(y & 15) * 16]);
        const int glow = glow_y_[y] * glow_all >> 8;
        if (spec.kind == AWNING) {
          const int base =
              int((spec.real ? LIT * 0.98f : 128) * shaded(k) * (1 - 0.10f * k / std::max(1, rows))) * room >> 8;
          const float left = ph - k - 0.5f;
          const bool valance = left < stripe * 0.95f;
          for (int x = a; x < b; ++x) {
            const float s = (x - x0 + 0.5f) / stripe, in = s - std::floor(s), q = in * 2 - 1;
            uint32_t on = 32;
            if (left < stripe / 2 + 1) {
              const float low = stripe / 2 * (1 - std::sqrt(std::max(0.0f, 1 - q * q)));
              on = uint32_t(32 * clamp01(left - low + 0.5f));
              if (!on) continue;
            }
            const int l = base - (valance ? 12 : 0) - (std::fabs(left - stripe * 0.95f) < 0.6f ? 22 : 0) +
                          (glow_x_[x] * glow >> 9) + int8_t(threads[x & 15]) / 2 + dither(x, y);
            const uint16_t color = (int(s) & 1 ? second_ : cloth_)[std::clamp(l, 0, 255)];
            row[x] = on >= 32 ? color : over(color, row[x], on);
          }
          continue;
        }
        float p = std::fmod(from, pitch) / pitch;
        if (p < 0) p += 1;
        int base = spec.real ? int(LIT * 0.90f) : 132;
        bool solid = true;
        if (spec.kind == SHUTTER) {
          solid = false;
          base = spec.real   ? int(LIT * ((p < 0.10f ? 0.55f : 1) * (0.62f + 0.46f * std::sin(p * PI) + 0.10f * p)))
                 : p < 0.12f ? 30
                             : 100 + int(100 * p);
        } else if (spec.kind == GARAGE) {
          solid = false;
          base = std::min(p, 1 - p) * pitch < 0.9f ? (spec.real ? 60 : 20) : spec.real ? int(LIT * 0.93f) : 128;
        }
        base = int(base * shaded(k)) * room >> 8;
        const float py = std::min(p, 1 - p) * pitch, inset = std::max(2.0f, pitch * 0.16f),
                    bevel = std::max(1.2f, spec.mm * 0.4f);
        for (int x = a; x < b; ++x) {
          int l = base - side_[x] + dither(x, y);
          if (solid) l += (glow_x_[x] * glow >> 8) + int8_t(threads[x & 15]) + (spec.real ? 0 : 0);
          else if (spec.kind == GARAGE && py > inset) {
            const float q = std::fmod(x - x0 + 0.5f, quarter), px = std::min(q, quarter - q),
                        in = std::min(px, py) - inset;
            if (in > 0 && in < bevel) l += py - inset < px - inset ? (p > 0.5f ? -44 : 26) : q < quarter / 2 ? -30 : 14;
          }
          row[x] = cloth_[std::clamp(l, 0, 255)];
        }
      }
    }
    if (spec.kind == AWNING) return;
    for (int k = body; k < rows; ++k) {
      const int y = row_of(k);
      if (outside(y)) continue;
      const auto row = out.row(y);
      float t = (k - body + 0.5f) / std::max(1, rows - body);
      if (up) t = 1 - t;
      const int l = tube_light(t, spec.real) * (spec.real ? int(room * 0.86f) : 256) >> 8;
      const int more = spec.real ? 0 : 1;
      for (int x = std::max(out.x0, x0 - more); x < std::min(out.x1, x1 + more); ++x)
        row[x] = cloth_[std::clamp(l + dither(x, y), 0, 255)];
    }
  }
  // A blind's slats in `rows` of it: they hang at their own places from the top, and the bottom bar gathers the lowest
  // ones as it rises (ha: shapes/venetian.ts). Open, a slat is seen on its edge and the view comes through. Slats alone
  // have no bottom bar: nothing gathers them, and the lowest is as wide as the others, so shut they close the window.
  void slats(int rows, float tilt) {
    slat_.assign(size_t(std::max(1, rows)), 0);
    light_.assign(size_t(std::max(1, rows)), 0);
    if (rows < 1) return;
    const float pitch0 = std::max(5.0f, spec.mm * (spec.real ? 4 : 3) * (spec.slats ? 1.35f : 1));
    const int n = std::max(3, int(std::lround(at.run.h / pitch0)));
    const float pitch = (at.run.h - at.bar) / n, stack = std::max(0.8f, pitch * 0.10f), open = clamp01(tilt / 100);
    const float full = std::max(1.5f, pitch * (0.24f + 0.80f * (1 - open)));
    for (int i = 0; i < n; ++i) {
      const float hang = pitch * (i + 0.5f), pushed = rows - (n - i - 0.5f) * stack;
      const float c = std::max(std::min(hang, pushed), (i + 0.5f) * stack * 0.5f);
      const float next = spec.slats ? pitch * (i + 1.5f) : std::min(pitch * (i + 1.5f), rows - (n - i - 1.5f) * stack),
                  gap = clamp01((next - c - stack) / std::max(0.1f, pitch - stack));
      const float thick = std::max(stack, stack + (full - stack) * gap);
      for (int y = std::max(0, int(c - thick / 2) - 1); y < std::min(rows, int(c + thick / 2) + 2); ++y) {
        const float on = clamp01(thick / 2 - std::fabs(y + 0.5f - c) + 0.5f);
        if (on <= 0) continue;
        const float q = clamp01((y + 0.5f - c) / thick + 0.5f);
        const float l = spec.real ? LIT * (0.62f + 0.46f * std::sin(q * PI) + 0.14f * q) : 255 * (0.98f - 0.80f * q);
        // Where two slats meet in a row, each covers its part of it: together they cover it all, and no line of the
        // view shows.
        const int part = int(std::lround(on * 32));
        if (part >= slat_[y]) light_[y] = uint8_t(std::clamp(l, 0.0f, 255.0f));
        slat_[y] = uint8_t(std::min(32, slat_[y] + part));
      }
    }
  }
};

}  // namespace cover_scene
