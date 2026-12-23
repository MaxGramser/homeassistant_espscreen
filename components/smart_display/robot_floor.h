#pragma once
// A robot vacuum on a floor, from above (docs/VACUUM.md, "A floor"): it leaves its dock, drives its lanes and leaves
// them clean, stands still when it is paused and finds its way home. A finger takes the robot itself. For a robot that
// draws no map, and for whoever likes it better; the lanes are made up, they say that it works and not where.
//
// What it knows: sizes in pixels, a palette, time and what the robot does. What it does not: LVGL, the theme, an
// entity. Pure, in pixels of 5-6-5 bits as cover_scene.h's: tests/test_robot_floor.cpp drives it on a PC.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>
#include "cover_scene.h"
#include "roomy.h"

namespace robot_floor {
using cover_scene::Rgb;
using cover_scene::mix;
using cover_scene::smooth;
using cover_scene::clamp01;
constexpr float PI = 3.14159265f;
struct V {
  float x = 0, y = 0;
};

inline float length(V a) { return std::hypot(a.x, a.y); }
inline V sub(V a, V b) { return {a.x - b.x, a.y - b.y}; }
inline float wrap(float a) {
  while (a > PI) a -= 2 * PI;
  while (a < -PI) a += 2 * PI;
  return a;
}

enum class Does : uint8_t { REST, CLEAN, PAUSE, HOME, ERROR };
struct Colours {
  Rgb ground, lane, lane_back, dust, body, rim, top, lens, dock, dock_line, light, shade;
};

struct Floor {
  int w = 0, h = 0;
  bool wood = false;
  float r = 24;  // the robot
  Colours c;
  std::vector<uint16_t, roomy::Allocator<uint16_t>> picture, bare;
  std::vector<uint8_t, roomy::Allocator<uint8_t>>
      clean;  // 0 not yet, else how it was driven over: 1..127 one way, 128..255 the other
  float dust = 0, dust_to = 0;

  Does does = Does::REST;
  V at, goal;
  float head = 0, speed = 0, brush = 0, lens = 0, t = 0, glow = 0, held = 0, shake = 0;
  bool home = true, finger = false, waits = false;
  float waited = 0;
  V hand;
  int leg = 0;
  bool upright = false;  // the lanes of this round run up and down
  std::vector<V> way;

  // ---- the room
  float dock_w() const { return r * 0.62f; }
  V dock() const { return {dock_w() + r * 0.62f, h * 0.5f}; }
  V door() const { return {dock().x + r * 1.9f, h * 0.5f}; }
  float edge() const { return r * 1.22f; }
  void lanes() {
    way.clear();
    const float x0 = dock_w() + r * 1.75f, x1 = w - edge(), y0 = edge(), y1 = h - edge();
    if (!upright) {
      const int n = std::max(2, int(std::lround((y1 - y0) / (r * 1.62f))) + 1);
      for (int i = 0; i < n; ++i) {
        const float y = y0 + (y1 - y0) * i / (n - 1);
        way.push_back({i % 2 ? x1 : x0, y});
        way.push_back({i % 2 ? x0 : x1, y});
      }
    } else {
      const int n = std::max(2, int(std::lround((x1 - x0) / (r * 1.62f))) + 1);
      for (int i = 0; i < n; ++i) {
        const float x = x1 - (x1 - x0) * i / (n - 1);
        way.push_back({x, i % 2 ? y0 : y1});
        way.push_back({x, i % 2 ? y1 : y0});
      }
    }
  }
  void size(int width, int height, float radius, bool planks) {
    w = width;
    h = height;
    r = radius;
    wood = planks;
    picture.assign(size_t(w) * h, 0);
    bare.assign(size_t(w) * h, 0);
    clean.assign(size_t(w) * h, 0);
    lanes();
    at = dock();
    head = PI;
    speed = 0;
    home = true;
    leg = 0;
    does = Does::REST;
    all();
  }
  static float noise(int x, int y) {
    uint32_t n = uint32_t(x) * 374761393u + uint32_t(y) * 668265263u;
    n = (n ^ n >> 13) * 1274126177u;
    return float((n ^ n >> 16) & 1023) / 1023;
  }
  Rgb ground(int x, int y) const {
    const uint8_t k = clean[size_t(y) * w + x];
    Rgb g = c.ground;
    const float plank = std::max(10.0f, r * 0.86f);
    if (wood) {
      const int row = int(y / plank);
      const float len = plank * 7.5f, off = noise(row, 3) * len;
      const int n = int((x + off) / len);
      const float into = y - row * plank, along = (x + off) - n * len;
      const float grain = std::sin((y * 1.9f + std::sin(x * 0.021f + row * 2.1f) * 3.2f)) * 0.5f +
                          std::sin(x * 0.013f + y * 0.7f + n) * 0.5f;
      g = mix(g, c.shade, 0.04f + 0.11f * noise(row, n + 11) + 0.035f * grain);
      if (into < 1 || along < 1) g = mix(g, c.shade, 0.38f);
    }
    if (k) {
      const bool back = k > 127;
      const float m = (back ? k - 128 : k) / 127.0f;
      const Rgb lane = back ? c.lane_back : c.lane;
      g = mix(g, lane, wood ? m * 0.42f : m);
    }
    if (dust > 0) {
      const float cell = std::max(8.0f, r * 0.50f);
      const int cx = int(x / cell), cy = int(y / cell);
      const float px = (cx + 0.2f + 0.6f * noise(cx, cy + 50)) * cell,
                  py = (cy + 0.2f + 0.6f * noise(cx + 70, cy)) * cell;
      const float in = edge() - r * 0.7f;
      if (noise(cx + 5, cy + 9) > 0.66f && px > dock_w() + r * 1.1f && px < w - in && py > in && py < h - in) {
        const size_t q = size_t(std::min(h - 1, int(py))) * w + std::min(w - 1, int(px));
        const float size = r * (0.022f + 0.045f * noise(cx + 1, cy + 2) * noise(cx + 4, cy + 8)),
                    d = std::hypot(x + 0.5f - px, y + 0.5f - py);
        const float there = clamp01(size + 0.5f - d) * dust * (1 - std::min(1.0f, (clean[q] & 127) / 60.0f));
        g = mix(g, c.dust, there * 0.7f);
      }
    }
    // The dock against the wall.
    const float dh = r * 0.80f, rr = r * 0.22f, dx = std::max(0.0f, x + 0.5f - (dock_w() - rr)),
                dy = std::max(0.0f, std::fabs(y + 0.5f - h * 0.5f) - (dh - rr));
    const float d = std::hypot(dx, dy) - rr;
    if (d < 4) {
      g = mix(g, c.shade, 0.28f * clamp01(1 - d / 4) * (d > 0 ? 1 : 0));
      g = mix(g, d > -1.3f ? c.dock_line : c.dock, clamp01(0.5f - d));
      if (std::fabs(std::fabs(y + 0.5f - h * 0.5f) - r * 0.26f) < r * 0.09f && x > dock_w() * 0.70f &&
          x < dock_w() * 0.90f)
        g = c.dock_line;
    }
    return g;
  }
  static uint16_t pack(Rgb g, int x, int y) { return cover_scene::pack(g, x, y); }
  float reach() const { return r * 1.5f; }

  // ---- the robot, worked out at a place between pixels
  // Each part is asked for only where it can be: a robot is 30 times a second a few thousand pixels, and most of them
  // are its plain back (docs/VACUUM.md has the cost). False where it leaves the ground as it was.
  bool robot(Rgb &g, float px, float py) const {
    const float dx = px - at.x - shake, dy = py - at.y, far = dx * dx + dy * dy;
    if (far > r * r * 2.25f) return false;
    const float lift = held * r * 0.10f, R = r * (1 + 0.06f * held), px1 = 1 / R, yy = dy + lift;
    const float u = (dx * ca + yy * sa) * px1, v = (-dx * sa + yy * ca) * px1, dd = u * u + v * v;
    bool there = false;
    auto cover = [&](float dist) { return clamp01(0.5f - dist * R); };
    if (dd > 0.90f) {  // the shadow it casts, and the side brush under its body
      const float sy = dy - r * 0.10f - lift * 1.6f, soft = r * (0.18f + 0.16f * held);
      const float sd = std::sqrt(dx * dx + sy * sy) - r;
      if (sd < soft) {
        g = mix(g, c.shade, (0.34f - 0.08f * held) * smooth(soft, -soft, sd));
        there = true;
      }
      const float bx = u - 0.70f, by = v - 0.66f;
      if (bx * bx + by * by < 0.30f) {
        for (int i = 0; i < 3; ++i) {
          const float q = std::clamp((bx * arm[i].x + by * arm[i].y) / (0.48f * 0.48f), 0.0f, 1.0f),
                      ex = bx - arm[i].x * q, ey = by - arm[i].y * q;
          const float on = cover(std::sqrt(ex * ex + ey * ey) - 0.035f);
          if (on > 0) {
            g = mix(g, c.rim, 0.9f * on);
            there = true;
          }
        }
      }
    }
    const float edge1 = 1 + px1;
    if (dd > edge1 * edge1) return there;
    const float d = std::sqrt(dd);
    Rgb b =
        mix(c.body, c.rim, 0.16f * smooth(0.55f, 1.0f, d) + 0.10f * clamp01(dy / r));  // a low dome, light from above
    if (d > 0.84f) {
      const float side =
          std::fabs(v) * 0.3809f - u * 0.9246f;  // over 0: past the bumper's end (1.18 rad from its nose)
      if (side < 0) {                            // the bumper
        b = mix(b, c.top, 0.85f * cover(0.885f - d));
        const float seam = cover(std::fabs(d - 0.885f) - 0.018f);
        if (seam > 0) b = mix(b, c.rim, 0.75f * seam);
      }
      if (d > 0.885f && u > -0.2f) b = mix(b, c.rim, 0.75f * cover(std::fabs(side) - 0.016f));
      b = mix(b, c.rim, 0.85f * cover(std::fabs(d - 0.985f) - 0.02f));
    }
    // the turret with its eye
    const float tx = u + 0.16f, tt = tx * tx + v * v;
    if (tt < 0.2116f) {
      const float td = std::sqrt(tt);
      b = mix(b, c.shade, 0.22f * smooth(0.46f, 0.32f, td));
      b = mix(b, c.top, cover(td - 0.33f));
      const float ring = cover(std::fabs(td - 0.33f) - 0.022f);
      if (ring > 0) b = mix(b, c.rim, 0.8f * ring);
      const float ex = tx - eye.x, ey = v - eye.y;
      if (ex * ex + ey * ey < 0.02f) b = mix(b, c.lens, cover(std::sqrt(ex * ex + ey * ey) - 0.085f));
    }
    // its light
    const float lx = u - 0.50f, ly = std::max(0.0f, std::fabs(v) - 0.13f), ll = lx * lx + ly * ly;
    if (ll < 0.09f) {
      const float ld = std::sqrt(ll);
      b = mix(b, c.light, glow * 0.45f * smooth(0.30f, 0.0f, ld));
      b = mix(b, mix(c.lens, c.light, glow), cover(ld - 0.055f));
    }
    g = mix(g, b, cover(d - 1));
    return true;
  }
  // What is the same for every pixel of one drawing.
  void pose() {
    ca = std::cos(head);
    sa = std::sin(head);
    eye = {std::cos(lens) * 0.18f, std::sin(lens) * 0.18f};
    for (int i = 0; i < 3; ++i)
      arm[i] = {std::cos(brush + i * 2 * PI / 3) * 0.48f, std::sin(brush + i * 2 * PI / 3) * 0.48f};
  }
  float ca = 1, sa = 0;
  V eye, arm[3];
  struct Room {
    int x0, y0, x1, y1;
  };
  Room room(V p) const {
    const float q = reach();
    return {std::max(0, int(p.x - q)), std::max(0, int(p.y - q)), std::min(w, int(p.x + q) + 2),
            std::min(h, int(p.y + q) + 2)};
  }
  static Rgb unpack(uint16_t p) {
    const int r5 = p >> 11, g6 = p >> 5 & 63, b5 = p & 31;
    return {uint8_t(r5 << 3 | r5 >> 2), uint8_t(g6 << 2 | g6 >> 4), uint8_t(b5 << 3 | b5 >> 2)};
  }
  // The robot over the floor, which is kept as it lies (`bare`): only a pixel that got clean is worked out again.
  void paint(Room q) {
    pose();
    for (int y = q.y0; y < q.y1; ++y)
      for (int x = q.x0; x < q.x1; ++x) {
        const size_t i = size_t(y) * w + x;
        picture[i] = bare[i];
        Rgb g = unpack(bare[i]);
        if (robot(g, x + 0.5f, y + 0.5f)) picture[i] = pack(g, x, y);
      }
  }
  void all() {
    for (int y = 0; y < h; ++y)
      for (int x = 0; x < w; ++x) bare[size_t(y) * w + x] = pack(ground(x, y), x, y);
    paint({0, 0, w, h});
  }

  // ---- how it drives
  void wipe() {
    // Lane by lane another tone, as a mown lawn; the way to the next lane still has the last one's.
    const bool back = (((leg - 1) / 2) & 1) != (upright ? 1 : 0);
    const Room q = room(at);
    for (int y = q.y0; y < q.y1; ++y)
      for (int x = q.x0; x < q.x1; ++x) {
        const float m = clamp01(r * 0.88f + 0.5f - std::hypot(x + 0.5f - at.x, y + 0.5f - at.y));
        if (m <= 0) continue;
        auto &k = clean[size_t(y) * w + x];
        const int had = k & 127, v = int(m * 127);
        if (m < 1 && v <= had) continue;
        const uint8_t now = uint8_t((back ? 128 : 0) | std::max(v, had));
        if (now == k) continue;
        k = now;
        bare[size_t(y) * w + x] = pack(ground(x, y), x, y);
      }
  }
  // Nose to the goal first, then off; it slows before it is there. True once it is.
  bool drive(V to, float top, float dt, bool backwards = false) {
    const V d = sub(to, at);
    const float far = length(d);
    if (far < r * 0.06f) {
      speed *= 0.5f;
      return true;
    }
    const float want = std::atan2(d.y, d.x) + (backwards ? PI : 0), off = wrap(want - head);
    const float most = 4.6f * dt;
    head = wrap(head + std::clamp(off * std::min(1.0f, dt * 9), -most, most));
    const float ahead = std::max(0.0f, std::cos(off) * 2.4f - 1.4f);
    const float brake = std::sqrt(2 * r * 7 * far), v = std::min(top, brake) * ahead;
    speed += std::clamp(v - speed, -r * 14 * dt, r * 7 * dt);
    const float go = std::min(far, speed * dt), a = backwards ? head + PI : head;
    at.x += std::cos(a) * go + (d.x / far) * go * 0.04f;
    at.y += std::sin(a) * go + (d.y / far) * go * 0.04f;
    return false;
  }
  void say(Does now) {
    if (now == does) return;
    if (now == Does::CLEAN && (does == Does::REST || home) && !finger) {
      if (home || does == Does::REST) {
        std::fill(clean.begin(), clean.end(), 0);
        upright = false;
        lanes();
        leg = 0;
        dust = 0;
        dust_to = 1;
        fresh = true;
      }
    }
    if (now == Does::CLEAN) waits = false;
    if (now == Does::REST && does != Does::REST) dust_to = 0;
    does = now;
  }
  // A robot met on its way: so far along, with the lanes it left.
  void along(float part) {
    float total = 0;
    V p = way[0];
    for (auto q : way) {
      total += length(sub(q, p));
      p = q;
    }
    float left = total * part;
    at = way[0];
    home = false;
    dust = dust_to = 1;
    does = Does::CLEAN;
    for (leg = 1; leg < int(way.size()); ++leg) {
      const V d = sub(way[leg], way[leg - 1]);
      const float n = length(d);
      head = std::atan2(d.y, d.x);
      for (float s = 0; s < std::min(n, left); s += r * 0.2f) {
        at = {way[leg - 1].x + d.x / n * s, way[leg - 1].y + d.y / n * s};
        wipe();
      }
      if (left < n) break;
      left -= n;
    }
    speed = r * 2.4f;
    all();
  }
  bool fresh = false;  // the whole floor is another picture
  bool leaving = false;
  bool moving() const {
    return finger || held > 0.01f || waits || does == Does::CLEAN || (does == Does::HOME) || does == Does::ERROR ||
           (does == Does::REST && !home) || dust != dust_to || std::fabs(glow - glow_to()) > 0.02f;
  }
  float glow_to() const {
    switch (does) {
      case Does::CLEAN: return 1;
      case Does::PAUSE: return 0.55f;
      case Does::HOME: return 0.6f + 0.4f * std::sin(t * 5);
      case Does::ERROR: return std::fmod(t, 1.1f) < 0.55f ? 1 : 0;
      default: return waits ? 0.5f - 0.5f * std::cos(t * 2.6f) : 0;
    }
  }
  void step(float dt) {
    t += dt;
    if (dust != dust_to) {
      dust = dust_to;
      fresh = true;
    }  // at once: a fade would work out every pixel of the floor ten times
    glow += (glow_to() - glow) * std::min(1.0f, dt * 10);
    held += ((finger ? 1 : 0) - held) * std::min(1.0f, dt * 14);
    shake = 0;
    const V before = at;
    if (finger) {
      // It goes with the finger and turns its nose the way it is pulled.
      const V d = sub(hand, at);
      at.x += d.x * std::min(1.0f, dt * 26);
      at.y += d.y * std::min(1.0f, dt * 26);
      at.x = std::clamp(at.x, dock().x, w - r * 1.05f);
      at.y = std::clamp(at.y, r * 1.05f, h - r * 1.05f);
      const V m = sub(at, before);
      if (length(m) > r * 0.015f) head = wrap(head + wrap(std::atan2(m.y, m.x) - head) * std::min(1.0f, dt * 12));
      home = false;
      speed = 0;
    } else if (does == Does::CLEAN) {
      if (home) {
        home = false;
        leaving = true;
      }
      if (leaving) {
        if (drive(door(), r * 2.2f, dt, true)) leaving = false;
      } else {
        if (leg >= int(way.size())) {
          upright = !upright;
          lanes();
          leg = 0;
        }
        if (drive(way[leg], r * 2.0f, dt)) ++leg;
        if (leg > 0) wipe();
      }
    } else if (does == Does::HOME || (does == Does::REST && !home && !waits)) {
      leaving = false;
      const float top = r * (does == Does::HOME ? 3.0f : 5.0f);
      if (std::fabs(at.y - dock().y) < r * 0.09f && at.x < door().x + r * 0.2f) {
        if (drive(dock(), r * 1.6f, dt)) {
          at = dock();
          head = PI;
          speed = 0;
          home = does == Does::REST;
        }
      } else drive(door(), top, dt);
    } else {
      speed = 0;
      if (does == Does::ERROR) {
        const float u = std::fmod(t, 2.2f);
        if (u < 0.5f) shake = std::sin(u * 44) * r * 0.06f * (1 - u / 0.5f);
      }
    }
    if (waits) {
      waited += dt;
      if (waited > 60) waits = false;
    }
    const float run = does == Does::CLEAN ? 1 : does == Does::HOME ? 0.35f : 0;
    brush += run * 5 * dt;
    lens += (run > 0 || waits ? 2.4f : 0) * dt;
  }
  bool on_robot(float x, float y) const { return std::hypot(x - at.x, y - at.y) < std::max(r * 1.35f, 24.0f); }
  bool by_dock() const { return at.x < dock().x + r * 1.3f && std::fabs(at.y - dock().y) < r * 1.5f; }
};
}  // namespace robot_floor
