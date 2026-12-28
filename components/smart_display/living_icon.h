#pragma once
// An icon that moves (docs/MOTION.md, "An icon that moves"): the outline of a Material Design icon in its own parts (a
// fan's blades, a flame's heart, a thermostat's arc), each with a small movement of its own. The icon is the first
// drawing and the last one: nothing is added to it, it keeps its one colour, and at rest it is the letter of the font,
// so nothing jumps when it starts or stops.
//
// What it knows: outlines, time, and a picture of 8-bit coverage. What it does not: LVGL, a label, an entity, when an
// icon runs (module_living_icons.cpp). Pure: tests/test_living_icon.cpp proves the first drawing, the last and the
// pace.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>
#include "living_icon_shapes.h"
#include "roomy.h"

namespace living_icon {
constexpr float PI = 3.14159265f;
constexpr float LOOP = 2.4f;  // seconds: the icon and the 24 drawings after it, and the icon again
enum class Kind : uint8_t { NONE, FIRE, SNOW, HEATCOOL, AUTO, DRY, FAN, ROBOT, AC, KINDS };
struct Shape {
  const uint8_t *n;
  int parts;
  const uint8_t *p;
  float spin, symmetry;
};  // degrees a second, and after how many it looks the same
template <size_t N>
constexpr Shape shape(const uint8_t (&n)[N], const uint8_t *p, float spin = 0, float symmetry = 0) {
  return {n, int(N), p, spin, symmetry};
}

inline Shape shape_of(Kind k) {
  switch (k) {
    case Kind::FIRE: return shape(FIRE_N, FIRE_P);
    case Kind::SNOW: return shape(SNOW_N, SNOW_P);
    case Kind::HEATCOOL: return shape(HEATCOOL_N, HEATCOOL_P);
    case Kind::AUTO: return shape(AUTO_N, AUTO_P);
    case Kind::DRY: return shape(DRY_N, DRY_P);
    case Kind::FAN: return shape(FAN_N, FAN_P, 75, 90);
    case Kind::ROBOT: return shape(ROBOT_N, ROBOT_P);
    case Kind::AC: return shape(AC_N, AC_P, 42, 90);
    default: return {nullptr, 0, nullptr, 0, 0};
  }
}

inline Kind kind_of(uint32_t glyph) {
  switch (glyph) {
    case 0xF0238: return Kind::FIRE;
    case 0xF0717: return Kind::SNOW;
    case 0xF1A79: return Kind::HEATCOOL;
    case 0xF1B17: return Kind::AUTO;
    case 0xF058E: return Kind::DRY;
    case 0xF0210: return Kind::FAN;
    case 0xF070D: return Kind::ROBOT;
    case 0xF001B: return Kind::AC;
    default: return Kind::NONE;
  }
}

inline float smooth(float a, float b, float v) {
  const float t = std::clamp((v - a) / (b - a), 0.0f, 1.0f);
  return t * t * (3 - 2 * t);
}

// ---- Coverage: the signed area each edge leaves in the pixels it crosses, summed along the row.
using Mask = std::vector<uint8_t, roomy::Allocator<uint8_t>>;
struct Raster {
  int w = 0, h = 0;
  std::vector<float, roomy::Allocator<float>> acc;
  void size(int width, int height) {
    w = width;
    h = height;
    acc.assign(size_t(w) * h + 2, 0.0f);
  }
  void line(float x0, float y0, float x1, float y1) {
    if (y0 == y1) return;
    const float dir = y0 < y1 ? 1.0f : -1.0f;
    if (dir < 0) {
      std::swap(x0, x1);
      std::swap(y0, y1);
    }
    const float dxdy = (x1 - x0) / (y1 - y0);
    if (y0 < 0) {
      x0 -= y0 * dxdy;
      y0 = 0;
    }
    float x = x0;
    for (int y = int(y0); y < std::min(h, int(std::ceil(y1))); ++y) {
      float *row = &acc[size_t(y) * w];
      const float dy = std::min(float(y + 1), y1) - std::max(float(y), y0), next = x + dxdy * dy, d = dy * dir;
      float a = std::clamp(std::min(x, next), 0.0f, w - 1.001f), b = std::clamp(std::max(x, next), 0.0f, w - 1.001f);
      const float fa = std::floor(a), cb = std::ceil(b);
      const int i = int(fa), j = int(cb);
      if (j <= i + 1) {
        const float m = 0.5f * (a + b) - fa;
        row[i] += d - d * m;
        row[i + 1] += d * m;
      } else {
        const float s = 1.0f / (b - a), xf = a - fa, a0 = 0.5f * s * (1 - xf) * (1 - xf), bf = b - cb + 1,
                    am = 0.5f * s * bf * bf;
        row[i] += d * a0;
        if (j == i + 2) row[i + 1] += d * (1 - a0 - am);
        else {
          const float a1 = s * (1.5f - xf);
          row[i + 1] += d * (a1 - a0);
          for (int k = i + 2; k < j - 1; ++k) row[k] += d * s;
          const float a2 = a1 + (j - i - 3) * s;
          row[j - 1] += d * (1 - a2 - am);
        }
        row[j] += d * am;
      }
      x = next;
    }
  }
  // Over what the picture holds already, and the raster is empty again.
  void into(Mask &mask, float strength = 1) {
    mask.resize(size_t(w) * h);
    for (int y = 0; y < h; ++y) {
      float sum = 0;
      for (int x = 0; x < w; ++x) {
        sum += acc[size_t(y) * w + x];
        const int v = int(std::min(std::fabs(sum), 1.0f) * strength * 255 + 0.5f);
        mask[size_t(y) * w + x] = uint8_t(std::max<int>(mask[size_t(y) * w + x], v));
      }
    }
    std::fill(acc.begin(), acc.end(), 0.0f);
  }
};

// The icons drawn from poses have a round of their own that begins and ends on the icon; 0 for the others.
inline float round_of(Kind k) { return k == Kind::FIRE ? 2.04f : k == Kind::DRY ? 3.4f : 0; }
// ---- How far it is in its movement.
struct Motion {
  bool runs = false;
  float life = 0;                                           // 0 at rest, 1 in full movement
  float t = 0;                                              // seconds of movement
  float turn = 0, speed = 0;                                // degrees, degrees a second
  float goal = 0, from = 0, leave = 0, left = 0, span = 1;  // the way a turning part coasts to rest
  bool rests() const { return !runs && life <= 0 && speed == 0; }
  void step(const Shape &s, Kind k, float dt) {
    if (const float round = round_of(k); round > 0) {
      // Drawn in rounds that begin and end on the icon: it stops at the end of the one it is in.
      if (runs || life > 0) t += dt;
      if (runs) life = 1;
      else if (life > 0 && std::floor(t / round) != std::floor((t - dt) / round)) {
        life = 0;
        t = 0;
      }
      return;
    }
    t += dt;
    if (runs) life = std::min(1.0f, life + dt / 1.2f);
    else life = std::max(0.0f, life - dt / 0.9f);
    if (s.spin <= 0) return;
    if (runs) {
      left = 0;
      speed += (s.spin - speed) * std::min(1.0f, dt * 1.6f);
      turn += speed * dt;
    } else if (speed != 0) {
      if (left <= 0) {  // where it comes to rest: the next place it looks as it does at rest, not too near
        leave = speed;
        from = turn;
        goal = std::ceil((turn + s.symmetry * 0.15f) / s.symmetry) * s.symmetry;
        left = span = std::min(6.0f, 2 * (goal - from) / std::max(leave, 1.0f));
      }
      left = std::max(0.0f, left - dt);
      const float u = 1 - left / span, u2 = u * u, u3 = u2 * u;
      turn = from * (2 * u3 - 3 * u2 + 1) + leave * span * (u3 - 2 * u2 + u) + goal * (3 * u2 - 2 * u3);
      if (left <= 0) {
        speed = 0;
        turn = 0;
      }
    }
    if (turn >= 360 && left <= 0) turn -= 360;
  }
};

struct Pt {
  float x, y;
};

inline Pt around(Pt p, float cx, float cy, float deg, float scale = 1) {
  const float a = deg * PI / 180, c = std::cos(a) * scale, s = std::sin(a) * scale;
  return {cx + (p.x - cx) * c - (p.y - cy) * s, cy + (p.x - cx) * s + (p.y - cy) * c};
}

// Where a point of a part stands now. The em of 512, y down; the icon's middle is (256, 256).
inline Pt place(Kind k, const Motion &m, int part, Pt p) {
  const float a = m.life, t = m.t;
  switch (k) {
    case Kind::SNOW: {
      // It freezes: the six arms draw in to the middle and grow out again, one after the other, and then it stands.
      if (part) return p;
      const float dx = p.x - 256, dy = p.y - 256, far = std::hypot(dx, dy);
      const int arm = int(std::lround((std::atan2(dy, dx) + PI / 2) / (PI / 3)) + 6) % 6;
      const float u = std::fmod(t, LOOP * 1.6f) / (LOOP * 1.6f) - arm * 0.05f;
      const float in = smooth(0.0f, 0.16f, u) * (1 - smooth(0.16f, 0.56f, u));
      const float grow = 1 - a * 0.20f * in * smooth(75, 150, far);
      return {256 + dx * grow, 256 + dy * grow};
    }
    case Kind::HEATCOOL: {
      if (part == 0) {  // the flake's half breathes away from the line
        const float d = a * 9 * (0.5f + 0.5f * -std::cos(t * 2 * PI / (LOOP * 1.5f)));
        return {p.x - d, p.y - d};
      }
      if (part == 1) return p;
      const float d = a * (9 - 9 * std::cos(t * 2 * PI / (LOOP * 1.5f)));
      const float dir = part == 2 ? -0.35f : part == 3 ? PI / 4 : 1.92f;  // each ray its own way out of the sun
      return {p.x + std::cos(dir) * d, p.y + std::sin(dir) * d};
    }
    case Kind::AUTO:
      // The dial runs back and up again, as a thermostat that looks for its place: the arc keeps its foot.
      if (part == 1) {
        const float u = std::fmod(t, LOOP * 2.5f) / (LOOP * 2.5f);
        const float back = smooth(0.0f, 0.24f, u) - smooth(0.44f, 0.86f, u);
        const float dx = p.x - 256, dy = p.y - 256, foot = 2.42f, far = std::hypot(dx, dy);
        float way = std::atan2(dy, dx) - foot;
        while (way < -0.3f) way += 2 * PI;
        const float angle = foot + way * (1 - a * 0.24f * back);
        return {256 + std::cos(angle) * far, 256 + std::sin(angle) * far};
      }
      return p;
    case Kind::FAN: return around(p, 256, 256, m.turn);
    case Kind::AC: return part ? p : around(p, 256, 149, m.turn);
    case Kind::ROBOT: {
      // It stays in the middle of its disc and turns on the spot: a little one way, a rest, a little the other way.
      const float u = std::sin(t * 1.01f), ease = u * (1.5f - 0.5f * u * u);
      return around(p, 256, 256, a * 24 * ease);
    }
    default: return p;
  }
}

// ---- Icons drawn from poses ----
// A shape of the picture: white, or cut out of it.
struct Poly {
  std::vector<Pt> p;
  bool cut;
};

// The flame. No shape of the icon changes: it breathes, in two uneven beats. The foot stands; the body draws in a
// little, more in height than in width; the hole, its heart, draws in most and sinks with it; the two tips stand a
// little apart while it is low. Seventeen steps of a round, in thousandths: the body's width and height, the tall tip
// and the small one to the side, the notch between them, the heart's size and its height over the foot.
namespace flame {
inline constexpr int16_t BEAT[][7] = {
    {1000, 1000, 0, 0, 0, 1000, 1000},  {1001, 999, 6, -3, -5, 984, 993},   {994, 981, 18, -12, -17, 927, 963},
    {980, 963, 22, -18, -20, 895, 942}, {964, 949, 20, -17, -16, 889, 931}, {949, 935, 19, -16, -14, 880, 919},
    {933, 913, 25, -20, -21, 834, 889}, {923, 892, 37, -29, -32, 777, 856}, {923, 887, 44, -33, -38, 754, 846},
    {932, 897, 39, -29, -33, 777, 860}, {940, 912, 31, -23, -26, 810, 880}, {946, 919, 29, -23, -25, 820, 889},
    {952, 919, 36, -28, -31, 803, 885}, {957, 919, 45, -33, -38, 782, 878}, {966, 926, 50, -37, -40, 779, 881},
    {977, 941, 43, -34, -34, 815, 903}, {990, 972, 19, -16, -16, 913, 955}};
constexpr int STEPS = int(sizeof(BEAT) / sizeof(BEAT[0]));
constexpr float FOOT = 446, MIDDLE = 255, HEART_X = 277, HEART_Y = 311;
template <class C, class P>
void pose(std::vector<Poly> &out, float f, const C *counts, const P *q, float scale) {
  const float at = f * STEPS;
  const int i = int(at) % STEPS, j = (i + 1) % STEPS;
  float b[7];
  for (int k = 0; k < 7; ++k) b[k] = (BEAT[i][k] + (BEAT[j][k] - BEAT[i][k]) * (at - std::floor(at))) / 1000.0f;
  for (int part = 0; part < 2; ++part) {
    Poly o{{}, part == 1};
    for (int n = 0; n < int(counts[part]); ++n, q += 2) {
      Pt p{q[0] * scale, q[1] * scale};
      if (part) {
        p = {MIDDLE + (HEART_X - MIDDLE) * b[0] + (p.x - HEART_X) * b[5],
             FOOT + (HEART_Y - FOOT) * b[6] + (p.y - HEART_Y) * b[5]};
      } else {
        const bool tall = p.x > 182;
        const float tip = tall ? smooth(300, 75, p.y) : smooth(305, 190, p.y),
                    notch = std::exp(-((p.x - 181) * (p.x - 181) + (p.y - 299) * (p.y - 299)) / 900);
        p = {MIDDLE + (p.x - MIDDLE) * b[0] + 290 * tip * (tall ? b[2] : b[3]),
             FOOT + (p.y - FOOT) * b[1] - 150 * notch * b[4]};
      }
      o.p.push_back(p);
    }
    out.push_back(std::move(o));
  }
}
}  // namespace flame
// The drop: it hangs and grows long, lets go and falls away while the next one swells where it hung, and comes to rest.
template <class C, class P>
void drop_pose(std::vector<Poly> &out, float u, const C *counts, int parts, const P *points, float scale) {
  auto copy = [&](auto &&where) {
    const P *q = points;
    for (int part = 0; part < parts; ++part) {
      Poly o{{}, part > 0};
      for (int i = 0; i < int(counts[part]); ++i, q += 2) o.p.push_back(where(Pt{q[0] * scale, q[1] * scale}));
      out.push_back(std::move(o));
    }
  };
  const float hang = smooth(0.02f, 0.34f, u), fall = std::clamp((u - 0.32f) / 0.26f, 0.0f, 1.0f),
              next = smooth(0.40f, 0.78f, u);
  copy([&](Pt p) {
    const float down = std::clamp((p.y - 69) / 358, 0.0f, 1.0f),
                size = 1 - 0.55f * fall * fall - 0.45f * smooth(0.7f, 1, fall);
    p = {256 + (p.x - 256) * (1 - 0.10f * hang), p.y + 46 * hang * down * (1 - fall)};
    return Pt{256 + (p.x - 256) * size, 248 + (p.y - 248) * size + 250 * fall * fall};
  });
  copy([&](Pt p) {
    const float size = next + 0.06f * std::sin(smooth(0.70f, 0.98f, u) * 2 * PI);
    return Pt{256 + (p.x - 256) * size, 69 + (p.y - 69) * size};
  });
}

inline void poses(Kind k, const Motion &m, std::vector<Poly> &out) {
  const float u = m.t / round_of(k), f = u - std::floor(u);
  if (k == Kind::FIRE) flame::pose(out, f, FIRE_N, FIRE_P, 2.0f);
  else drop_pose(out, f, DRY_N, int(sizeof(DRY_N)), DRY_P, 2.0f);
}

// The icon with an em of `em` pixels, its middle at (cx, cy) of a picture w by h.
inline void draw(Kind k, const Motion &m, Raster &r, Mask &mask, int w, int h, float em, float cx, float cy) {
  const Shape s = shape_of(k);
  r.size(w, h);
  mask.assign(size_t(w) * h, 0);
  const float unit = em / 512;
  if (round_of(k) > 0) {
    std::vector<Poly> shapes;
    Mask holes(size_t(w) * h, 0);
    poses(k, m, shapes);
    for (const bool cut : {false, true}) {
      for (const auto &o : shapes)
        if (o.cut == cut) {
          float area = 0;  // all the same way round, so where two lie over each other nothing cancels out
          for (size_t i = 0, j = o.p.size() - 1; i < o.p.size(); j = i++)
            area += o.p[j].x * o.p[i].y - o.p[i].x * o.p[j].y;
          for (size_t i = 0, j = o.p.size() - 1; i < o.p.size(); j = i++) {
            const Pt a = area > 0 ? o.p[j] : o.p[i], b = area > 0 ? o.p[i] : o.p[j];
            r.line(cx + (a.x - 256) * unit, cy + (a.y - 256) * unit, cx + (b.x - 256) * unit, cy + (b.y - 256) * unit);
          }
        }
      r.into(cut ? holes : mask);
    }
    for (size_t i = 0; i < mask.size(); ++i) mask[i] = uint8_t(mask[i] * (255 - holes[i]) / 255);
    return;
  }
  const uint8_t *q = s.p;
  for (int part = 0; part < s.parts; ++part) {
    Pt first{}, last{};
    for (int i = 0; i < s.n[part]; ++i, q += 2) {
      Pt p = place(k, m, part, {q[0] * 2.0f, q[1] * 2.0f});
      p = {cx + (p.x - 256) * unit, cy + (p.y - 256) * unit};
      if (i) r.line(last.x, last.y, p.x, p.y);
      else first = p;
      last = p;
    }
    r.line(last.x, last.y, first.x, first.y);
  }
  r.into(mask);
}
}  // namespace living_icon
