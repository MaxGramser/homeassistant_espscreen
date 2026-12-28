// A robot on its floor (robot_floor.h): out of its dock, along its lanes, standing, home again, and under a finger.
#include "components/smart_display/robot_floor.h"
#include <cassert>
#include <cstdio>

using namespace robot_floor;
constexpr float DT = 1 / 30.0f;
static Floor room(int w = 446, int h = 188, float r = 27) { Floor f; f.size(w, h, r, false); return f; }
static float run(Floor &f, float seconds) { float t = 0; while (t < seconds && f.moving()) { f.step(DT); t += DT; } return t; }
static int cleaned(const Floor &f) { int n = 0; for (auto k : f.clean) n += (k & 127) > 60; return n; }

int main() {
  // In its dock nothing moves.
  { Floor f = room(); assert(f.home && !f.moving() && length(sub(f.at, f.dock())) < 0.1f); }
  // It cleans: it leaves the dock, every lane gets clean, and it stays in the room. Then it goes on the other way.
  {
    Floor f = room();
    f.say(Does::CLEAN);
    for (int i = 0; i < 30 * 70; ++i) {
      const V was = f.at;
      f.step(DT);
      assert(f.at.x > 0 && f.at.x < f.w && f.at.y > 0 && f.at.y < f.h);
      assert(length(sub(f.at, was)) < f.r * 0.25f);  // no leap
    }
    assert(!f.home && cleaned(f) > f.w * f.h * 6 / 10);
    // Paused it stands, its light on; its clock may stop.
    f.say(Does::PAUSE);
    const V at = f.at;
    run(f, 5);
    assert(length(sub(f.at, at)) < 0.01f && !f.moving());
    // Home, into the dock, and quiet there.
    f.say(Does::HOME);
    for (int i = 0; i < 30 * 15; ++i) f.step(DT);
    assert(f.by_dock());
    f.say(Does::REST);
    assert(run(f, 20) < 20 && f.home && length(sub(f.at, f.dock())) < 0.5f);
  }
  // A run that was on its way already stands as far along as it is, its lanes behind it.
  { Floor a = room(), b = room(); a.along(0.2f); b.along(0.8f); assert(cleaned(b) > cleaned(a) * 2 && a.does == Does::CLEAN); }
  // Asked to start, it waits where it is with a breathing light, until it is told.
  {
    Floor f = room();
    f.waits = true;
    const V at = f.at;
    float low = 1, high = 0;
    for (int i = 0; i < 200; ++i) { f.step(DT); low = std::min(low, f.glow); high = std::max(high, f.glow); }
    assert(f.moving() && length(sub(f.at, at)) < 0.01f && low < 0.2f && high > 0.8f);
  }
  // A finger takes it from its dock and it comes along; let go without a start, it finds its way back.
  {
    Floor f = room();
    assert(f.on_robot(f.at.x, f.at.y) && !f.on_robot(f.w * 0.8f, f.h * 0.8f));
    f.finger = true; f.hand = {260, 120};
    for (int i = 0; i < 40; ++i) f.step(DT);
    assert(length(sub(f.at, f.hand)) < 2 && !f.by_dock());
    f.finger = false;
    assert(run(f, 20) < 20 && f.home);
  }
  // Any size of tile: lanes inside the room, pictures as large as it.
  for (const auto &s : {std::array<int, 2>{216, 188}, {746, 300}, {180, 90}}) {
    Floor f = room(s[0], s[1], std::clamp(s[1] * 0.145f, 12.0f, 45.0f));
    assert(f.way.size() >= 4 && f.picture.size() == size_t(s[0]) * s[1]);
    f.say(Does::CLEAN);
    for (int i = 0; i < 600; ++i) f.step(DT);
    assert(cleaned(f) > 0);
  }
  puts("robot floor: dock, lanes, pause, home, a run on its way, a start that waits, a finger and every size");
}
