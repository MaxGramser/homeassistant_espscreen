#pragma once
// The light a scene gives, as colours to paint with (the displays Disc and Colours of a scene's tile, module
// scene_tiles, docs/SCENES.md): the whole card, or the disc its sign stands on.
//
// It is no map of the lamps. The app puts lamps alike together and says how much each colour counts
// (screen_manager/app/scene_light.py); this mixes those few into one soft picture that is pleasant to look at and that
// words can stand on. A scene of much light is pale and bright. In one of little light the colours come closer together
// and calmer, as in a room by candlelight, and a shade rises from the foot; its top stays light, so no card turns dark.
//
// What it knows: a size, colours and how far a wave of light has come. What it does not know: LVGL, an entity, the
// theme. Pure, so tests/test_scene_colours.cpp runs it on a PC.
//
// The picture has no edge in it anywhere, so it is worked out at the corners of cells of at least eight pixels and a
// pixel takes its place between four of them: three sums and the dither.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>
#include "ground_ink.h"
#include "rgb565.h"
#include "roomy.h"

namespace scene_colours {
using rgb565::clamp01;
using rgb565::smooth;

constexpr int MOST = 5;  // colours; more turn to mud on a card

// What the app says of a scene. `count` 0: nothing is known of its lamps, and the tile is the standard one.
struct Light {
  struct Colour {
    uint32_t rgb = 0;
    uint16_t weight = 0;  // in hundredths
    bool operator==(const Colour &o) const { return rgb == o.rgb && weight == o.weight; }
  };
  std::array<Colour, MOST> colours{};
  uint8_t count = 0, level = 0;  // level: how much light it gives in all, 0 to 100
  bool operator==(const Light &o) const { return count == o.count && level == o.level && colours == o.colours; }
  bool operator!=(const Light &o) const { return !(*this == o); }
};

enum class Form : uint8_t { DISC, ROW, TALL };  // the sign's disc; a card read from left to right; one from top to foot

// A ring of light that runs out over the picture when the scene is turned on. Places in parts of the width and height.
struct Wave {
  float x = 0, y = 0, far = 0, wide = 1, much = 0;
};

// Where the picture gives way to words that read on it with neither ink (ground_ink::Way::LIGHTER): over its whole
// height or width, never as a patch.
struct Calm {
  ground_ink::Rgb to;
  float much = 0;             // 0 to 1
  float from = 0, whole = 0;  // where it begins and where it is whole, in parts of the run
};

struct Field {
  float r = 0, g = 0, b = 0;
};

// A colour as the eye takes it (OKLab): how light it is, and its hue in two parts. From and to parts squared, as
// `Field`s are mixed.
struct Seen {
  float light, a, b;
};

inline Seen seen(const Field &c) {
  const float l = std::cbrt(0.4122f * c.r + 0.5363f * c.g + 0.0515f * c.b),
              m = std::cbrt(0.2119f * c.r + 0.6807f * c.g + 0.1074f * c.b),
              s = std::cbrt(0.0883f * c.r + 0.2817f * c.g + 0.6300f * c.b);
  return {0.2105f * l + 0.7936f * m - 0.0041f * s, 1.9780f * l - 2.4286f * m + 0.4506f * s,
          0.0259f * l + 0.7828f * m - 0.8087f * s};
}

inline Field field(const Seen &c) {
  auto cube = [](float v) { return v * v * v; };
  const float l = cube(c.light + 0.3963f * c.a + 0.2158f * c.b), m = cube(c.light - 0.1056f * c.a - 0.0639f * c.b),
              s = cube(c.light - 0.0895f * c.a - 1.2915f * c.b);
  return {clamp01(4.0767f * l - 3.3077f * m + 0.2310f * s), clamp01(-1.2684f * l + 2.6098f * m - 0.3413f * s),
          clamp01(-0.0042f * l - 0.7034f * m + 1.7076f * s)};
}

// ---- the picture
class Painting {
 public:
  Form form = Form::DISC;
  int w = 0, h = 0;

  void lay(const Light &light, Form shape, int width, int height) {
    form = shape, w = width, h = height, level_ = light.level / 100.0f, count_ = std::min<int>(light.count, MOST);
    soft_ = smooth(BRIGHT, DIM, level_);
    std::array<Source, MOST> in{};
    for (int i = 0; i < count_; ++i) {
      const auto c = ground_ink::rgb(light.colours[i].rgb);
      auto square = [](uint8_t v) { return v / 255.0f * (v / 255.0f); };
      in[i].colour = {square(c.r), square(c.g), square(c.b)};
      in[i].weight = light.colours[i].weight / 100.0f;
      in[i].tone = ground_ink::tone(c);
    }
    if (soft_ > 0) soften(in);
    if (form == Form::DISC) round(in);
    else run(in);
  }

  // The colour at a pixel, each part 0 to 1.
  Field at(float x, float y, const Wave &wave = {}) const {
    Field sum{};
    float all = 1e-9f;
    for (int i = 0; i < count_; ++i) {
      const Source &s = at_[i];
      const float dx = x - s.x, dy = y - s.y;
      const float q = s.much * std::exp(-(dx * dx * s.qx + dy * dy * s.qy)) + 1e-7f;
      sum.r += s.colour.r * q, sum.g += s.colour.g * q, sum.b += s.colour.b * q;
      all += q;
    }
    // White over the colours, and what a wave brings on top of it.
    float white, passing = 0;
    if (form == Form::DISC) {
      const float dx = x / w - 0.32f, dy = y / h - 0.2f;
      white = 0.03f + 0.20f * std::exp(-(dx * dx + dy * dy) / (0.42f * 0.42f));
      passing = 0.5f * wave.much;
    } else {
      const float dx = x - 0.72f * w, dy = y - 0.1f * h, reach = 0.55f * std::hypot(float(w), float(h));
      white = 0.05f + 0.17f * level_ * level_ + 0.13f * std::exp(-(dx * dx + dy * dy) / (reach * reach));
      if (wave.much > 0) {
        const float off = (std::hypot(x - wave.x * w, y - wave.y * h) - wave.far) / wave.wide;
        passing = 0.6f * wave.much * std::exp(-off * off);
      }
    }
    auto whiten = [](Field &c, float much) {
      for (float *v : {&c.r, &c.g, &c.b}) *v += (1 - *v) * much;
    };
    Field c{std::sqrt(sum.r / all), std::sqrt(sum.g / all), std::sqrt(sum.b / all)};
    whiten(c, white);
    if (soft_ > 0) shade(c, y);
    // Light goes over the shade: a wave, and behind the sign of a disc, so a deep tint of its own colour reads there
    // (ground_ink::deep).
    passing = clamp01(passing / (1 - white));
    if (form == Form::DISC)
      passing = 1 - (1 - passing) * (1 - 0.58f * smooth(0.52f, 0.20f, std::hypot(x / w - 0.5f, y / h - 0.5f)));
    whiten(c, passing);
    return c;
  }

  // What lies behind words in this box, for ground_ink::read.
  std::vector<ground_ink::Rgb> behind(float x, float y, float wide, float high, int columns, int rows) const {
    std::vector<ground_ink::Rgb> points;
    points.reserve(size_t(columns) * rows);
    for (int j = 0; j < rows; ++j)
      for (int i = 0; i < columns; ++i) {
        const Field c = at(x + wide * i / (columns - 1), y + high * j / (rows - 1));
        auto byte = [](float v) { return uint8_t(clamp01(v) * 255 + 0.5f); };
        points.push_back({byte(c.r), byte(c.g), byte(c.b)});
      }
    return points;
  }

  // How much of the calm colour a place takes.
  float calm_at(const Calm &calm, float x, float y) const {
    if (calm.much <= 0) return 0;
    return calm.much * smooth(calm.from, calm.whole, form == Form::ROW ? x / w : y / h);
  }

 private:
  struct Source {
    Field colour;  // squared, as light adds up
    float weight = 0, tone = 0, x = 0, y = 0, qx = 0, qy = 0, much = 1;
  };
  std::array<Source, MOST> at_{};
  int count_ = 0;
  float level_ = 0, soft_ = 0;  // how much light, and how far that makes it a scene of little light, 0 to 1
  static constexpr float BRIGHT = 0.85f, DIM = 0.30f;  // the levels between which it turns into one

  // Little light: the colours come closer to what they are together, and calmer.
  void soften(std::array<Source, MOST> &in) const {
    std::array<Seen, MOST> each{};
    Seen middle{};
    float all = 0;
    for (int i = 0; i < count_; ++i) {
      each[i] = seen(in[i].colour);
      const float q = 0.35f + std::sqrt(in[i].weight);
      middle.light += each[i].light * q, middle.a += each[i].a * q, middle.b += each[i].b * q, all += q;
    }
    const float closer = 0.5f * soft_, calmer = 1 - 0.22f * soft_;
    for (int i = 0; i < count_; ++i) {
      auto to = [&](float v, float m) { return v + (m / all - v) * closer; };
      Seen c{to(each[i].light, middle.light), to(each[i].a, middle.a) * calmer, to(each[i].b, middle.b) * calmer};
      c.light += (0.83f - c.light) * 0.35f * soft_;
      in[i].colour = field(c);
    }
  }

  // And a shade from the foot up: less of the same light, and fuller in colour, or it would look grey. Lighter on a
  // card whose words stand at its foot.
  void shade(Field &c, float y) const {
    const float much = (form == Form::TALL ? 0.15f : 0.25f) * soft_ * smooth(0.2f, 1.02f, y / h);
    const float left = (1 - much) * std::sqrt(1 - much);
    const float grey = 0.30f * c.r + 0.59f * c.g + 0.11f * c.b, full = 1 + much;
    for (float *v : {&c.r, &c.g, &c.b}) *v = clamp01((grey + (*v - grey) * full) * left);
  }

  static float over_square(float v) { return 1 / (v * v); }

  // Over a card: from its lightest colour to its deepest, each as wide as it counts. Left to right on a card that is
  // read so, from the foot up on one whose words stand at its foot.
  void run(std::array<Source, MOST> in) {
    std::stable_sort(in.begin(), in.begin() + count_, [](const Source &a, const Source &b) { return a.tone > b.tone; });
    const bool row = form == Form::ROW;
    const float length = float(row ? w : h), across = float(row ? h : w);
    std::array<float, MOST> part{};
    float all = 0, before = 0;
    for (int i = 0; i < count_; ++i) all += part[i] = 0.35f + std::sqrt(in[i].weight);
    for (int i = 0; i < count_; ++i) {
      Source s = in[i];
      const float share = part[i] / all, middle = before + share / 2;
      before += share;
      const float side = count_ < 2 ? 0.5f : row ? (i & 1 ? 0.12f : 0.88f) : (i & 1 ? 0.1f : 0.9f);
      const float q = over_square(length * (0.16f + 0.30f * share)), aside = over_square(across * 1.15f);
      s.x = row ? middle * w : side * w, s.y = row ? side * h : (1 - middle) * h;
      s.qx = row ? q : aside, s.qy = row ? aside : q;
      at_[i] = s;
    }
  }

  // On a disc: around its middle, the strongest at the top left.
  void round(const std::array<Source, MOST> &in) {
    const float q = over_square(w * 0.27f), out = count_ > 1 ? 0.36f : 0;
    for (int i = 0; i < count_; ++i) {
      Source s = in[i];
      const float turn = -2.5f + i * 2 * rgb565::PI / std::max(2, count_);
      s.x = w * (0.5f + out * std::cos(turn)), s.y = h * (0.5f + out * std::sin(turn));
      s.qx = s.qy = q;
      s.much = 0.45f + 0.6f * s.weight;
      at_[i] = s;
    }
  }
};

// ---- its pixels
struct Scene : roomy::InPsram {
  int w = 0, h = 0, cell = 8, columns = 0, rows = 0;
  struct Point {
    int32_t r, g, b;
  };
  roomy::List<Point> points;  // 0 to 255, in 1/4096

  void set(const Painting &p, const Calm &calm, const Wave &wave = {}) {
    w = p.w, h = p.h;
    // At most about 48 cells along the longer side: a picture over a whole glass is as smooth, and as quick to work
    // out.
    cell = std::max(p.form == Form::DISC ? 4 : 8, (std::max(w, h) + 47) / 48);
    columns = (w - 1) / cell + 2, rows = (h - 1) / cell + 2;
    points.resize(size_t(columns) * rows);
    for (int j = 0; j < rows; ++j)
      for (int i = 0; i < columns; ++i) {
        const float x = float(i * cell), y = float(j * cell), k = p.calm_at(calm, x, y);
        const Field c = p.at(x, y, wave);
        auto one = [&](float v, uint8_t to) { return int32_t(clamp01(v + (to / 255.0f - v) * k) * 255 * 4096); };
        points[size_t(j) * columns + i] = {one(c.r, calm.to.r), one(c.g, calm.to.g), one(c.b, calm.to.b)};
      }
  }
  bool ready(int width, int height) const { return w == width && h == height && !points.empty(); }

  void paint(const rgb565::Into &out) const {
    for (int y = out.y0; y < out.y1; ++y) {
      const auto row = out.row(y);
      const Point *over = &points[size_t(y / cell) * columns], *under = over + columns;
      const int down = y % cell;
      auto mid = [&](int32_t a, int32_t b) { return a + (b - a) / cell * down; };
      for (int x = out.x0; x < out.x1;) {
        const int i = x / cell, end = std::min(out.x1, (i + 1) * cell);
        const Point left{mid(over[i].r, under[i].r), mid(over[i].g, under[i].g), mid(over[i].b, under[i].b)};
        const Point right{mid(over[i + 1].r, under[i + 1].r), mid(over[i + 1].g, under[i + 1].g),
                          mid(over[i + 1].b, under[i + 1].b)};
        const Point step{(right.r - left.r) / cell, (right.g - left.g) / cell, (right.b - left.b) / cell};
        const int in = x - i * cell;
        Point c{left.r + step.r * in, left.g + step.g * in, left.b + step.b * in};
        for (; x < end; ++x, c.r += step.r, c.g += step.g, c.b += step.b) row[x] = pack(c, x, y);
      }
    }
  }

 private:
  // As rgb565::pack, with what lies between two of the 256 tones still there: a slow run shows no bands.
  static uint16_t pack(const Point &c, int x, int y) {
    constexpr uint32_t WHOLE = 255 * 4096;
    const uint32_t d = (rgb565::BAYER[y & 3][x & 3] * 2 + 1) * (WHOLE / 32);  // how much of a step is a step here
    auto part = [&](int32_t v, uint32_t most) { return (uint32_t(v) * most + d) / WHOLE; };
    return uint16_t(part(c.r, 31) << 11 | part(c.g, 63) << 5 | part(c.b, 31));
  }
};
}  // namespace scene_colours
