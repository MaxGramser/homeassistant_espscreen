#pragma once
// A robot vacuum on its own map (docs/VACUUM.md, "The robot on its map"). Home Assistant makes a new picture of the map
// once in forty to sixty seconds; the robot's place comes every few seconds (screen_manager/app/vacuum_live.py). So the
// picture is the ground, without a robot on it, and the robot and the lane it leaves are the screen's own: it drives
// from one reported place to the next in the time between two reports, and when none comes it stands where it was last
// seen, as a cover does (docs/COVERS.md). Nothing is guessed: while it cleans and no place comes, it turns small rounds
// where it was last seen, which say that it works and leave no lane. Pure: tests/test_map_robot.cpp.
#include <cstring>
#include "robot_floor.h"
namespace map_robot {
using robot_floor::V;
// Waves that go out from a robot at work, as the alarm's heartbeat does (alarm_panel_lvgl.h), so a glance finds it on a
// floor of its own colour: rings that leave its body every WAVE seconds and fade as they grow to REACH of its radius.
// `far` is a distance in its radius, `t` its clock; 0 is no wave, 1 a full one.
constexpr float WAVE = 2.4f, WAVES = 2, REACH = 3.2f;
inline float wave(float far, float t, float r) {
  if (far < 1 || far > REACH + 0.5f) return 0;
  const float thick =
      std::max(0.14f, 1.6f / std::max(1.0f, r));  // in its radius: never thinner than a pixel and a half
  float most = 0;
  for (int i = 0; i < int(WAVES); ++i) {
    const float p = std::fmod(t / WAVE + i / WAVES, 1.0f);  // 0: it leaves the body, 1: it is gone
    const float at = 1 + p * (REACH - 1), fade = (1 - p) * (1 - p);
    const float on = robot_floor::clamp01(1 - std::fabs(far - at) / thick);
    most = std::max(most, on * fade * robot_floor::smooth(0.0f, 0.12f, p));
  }
  return most;
}

struct Map {
  int w = 0, h = 0;                      // the map's room on the tile
  float px = 0, py = 0, pw = 0, ph = 0;  // the picture in it
  robot_floor::Floor robot;
  std::vector<uint8_t, roomy::Allocator<uint8_t>> lane;  // where it has been
  bool known = false, unseen = false;
  std::vector<uint8_t, roomy::Allocator<uint8_t>> stamp;
  float stamp_for = 0;
  V from, to;
  float span = 0, gone = 0, since = 0, wide = 5, shape = 0, body = 0;
  float rounds = 0, turn = 0;  // how far it is in its small rounds (0: it stands), and where in one
  static constexpr float ROUND = 3.6f, OUT = 0.62f;  // seconds a round, and how far out in its own radius
  // True when the room or the picture's shape changed: the lane is drawn again from its places.
  // `across`: how wide the robot is, in parts of the picture's width (0: not known). Then it and its lane are as large
  // as they are in the house, the robot never smaller than `radius`, which a glance still finds, nor larger than
  // `most`.
  bool size(int width, int height, float ratio, float radius, float across = 0, float most = 1e6f) {
    if (w == width && h == height && shape == ratio && body == across) return false;
    shape = ratio;
    body = across;
    w = width;
    h = height;
    const float scale = std::min(w / ratio, float(h));
    pw = scale * ratio;
    ph = scale;
    px = (w - pw) / 2;
    py = (h - ph) / 2;
    robot.w = w;
    robot.h = h;
    robot.r = std::clamp(pw * across / 2, radius, std::max(radius, most));
    wide = std::max(2.0f, pw * (across > 0 ? across * 0.43f : 0.0165f));  // its brushes: a little within its body
    lane.assign(size_t(w) * h, 0);
    known = false;
    return true;
  }
  V place(float x, float y) const { return {px + x * pw, py + y * ph}; }
  // `blind`: how it came here nobody saw (vacuum_live::far), so it is there soon and leaves no lane.
  void report(float x, float y, bool blind = false) {
    const V p = place(x, y);
    if (!known) {
      known = true;
      robot.at = from = to = p;
      span = gone = since = rounds = turn = 0;
      robot.head = -robot_floor::PI / 2;
      return;
    }
    if (robot_floor::length(robot_floor::sub(p, to)) < 0.3f) return;
    from = robot.at;
    to = p;
    gone = 0;
    span = blind ? 0.9f : std::clamp(since * 1.06f, 0.7f, 8.0f);
    since = 0;
    unseen = blind;
  }
  void clear() { std::fill(lane.begin(), lane.end(), 0); }
  void wipe() { wipe(robot.at); }
  void wipe(V at) {
    const int x0 = std::max(0, int(at.x - wide - 1)), x1 = std::min(w, int(at.x + wide + 2)),
              y0 = std::max(0, int(at.y - wide - 1)), y1 = std::min(h, int(at.y + wide + 2));
    for (int y = y0; y < y1; ++y)
      for (int x = x0; x < x1; ++x) {
        const float m = robot_floor::clamp01(wide + 0.5f - std::hypot(x + 0.5f - at.x, y + 0.5f - at.y));
        auto &k = lane[size_t(y) * w + x];
        k = std::max(k, uint8_t(m * 255));
      }
  }
  // One of many places of a lane, at a whole pixel: the same round stamp each time, worked out once for its size.
  void dab(V at) {
    const int reach = int(wide) + 1, side = reach * 2 + 1;
    if (stamp_for != wide) {
      stamp_for = wide;
      stamp.resize(size_t(side) * side);
      for (int y = 0; y < side; ++y)
        for (int x = 0; x < side; ++x)
          stamp[size_t(y) * side + x] =
              uint8_t(robot_floor::clamp01(wide + 0.5f - std::hypot(float(x - reach), float(y - reach))) * 255);
    }
    const int cx = int(std::lround(at.x - 0.5f)), cy = int(std::lround(at.y - 0.5f));
    for (int y = std::max(0, cy - reach); y <= std::min(h - 1, cy + reach); ++y) {
      const uint8_t *from = &stamp[size_t(y - cy + reach) * side];
      uint8_t *row = &lane[size_t(y) * w];
      for (int x = std::max(0, cx - reach); x <= std::min(w - 1, cx + reach); ++x)
        row[x] = std::max(row[x], from[x - cx + reach]);
    }
  }
  // The lane between two places it was at, for a tile that is made again halfway a run.
  void wipe(V a, V b) {
    const V d = robot_floor::sub(b, a);
    const int n = std::max(1, int(robot_floor::length(d) / std::max(1.0f, wide * 0.4f)));
    for (int i = 0; i <= n; ++i) wipe(V{a.x + d.x * i / n, a.y + d.y * i / n});
  }
  void step(float dt, bool works, bool starting, bool cleans, bool waits = false) {
    since += dt;
    robot.t += dt;
    const float light = starting ? 0.5f + 0.5f * std::sin(robot.t * 3.2f) : works ? 1 : 0;
    robot.glow += (light - robot.glow) * std::min(1.0f, dt * 6);
    if (works || starting) robot.lens += 2.4f * dt;
    if (gone < span) {
      gone = std::min(span, gone + dt);
      const float u = gone / span;
      const V d = robot_floor::sub(to, from);
      robot.at = {from.x + d.x * u, from.y + d.y * u};
      robot.head = robot_floor::wrap(robot.head +
                                     robot_floor::wrap(std::atan2(d.y, d.x) - robot.head) * std::min(1.0f, dt * 4.5f));
      robot.brush += 5 * dt;
      rounds = 0;  // it left from where its round had brought it
    } else if (known && (waits || rounds > 0)) {
      rounds += ((waits ? 1 : 0) - rounds) * std::min(1.0f, dt * 2.5f);
      if (!waits && rounds < 0.02f) rounds = 0;
      turn = robot_floor::wrap(turn + 2 * robot_floor::PI / ROUND * dt);
      const float out = robot.r * OUT * rounds;
      robot.at = {to.x + std::sin(turn) * out, to.y - std::cos(turn) * out};
      if (waits)
        robot.head = robot_floor::wrap(robot.head + robot_floor::wrap(turn - robot.head) * std::min(1.0f, dt * 4.5f));
      robot.brush += 5 * rounds * dt;
    }
    if (cleans && known && rounds == 0 && !(unseen && gone < span)) wipe();
  }
  bool moving(bool works, bool starting) const {
    return works || starting || gone < span || rounds > 0 || robot.glow > 0.02f;
  }
};
}  // namespace map_robot
