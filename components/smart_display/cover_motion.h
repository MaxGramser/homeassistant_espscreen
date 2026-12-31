#pragma once
// How a cover moves on the glass (docs/COVERS.md, "How it moves"), after Home Assistant's cover dialog
// (src/state-control/cover: spring.ts, wave.ts, ha-state-control-cover.ts).
//
// Two things are shown and they may stand apart. The cover itself is where Home Assistant last said it is, and glides
// there. Its handle is where it was sent: it goes there at once and waits for the cover. While a finger holds the
// handle both follow the finger, one to one; let go, the cover glides back to where it really is and the handle stays.
// A finger may take the handle at any moment, also while the cover is on its way: the drag starts from where the handle
// stands, and what it was sent to before is forgotten when a new place goes out.
//
// Many covers say "opening" at once and their new position only when they stand still. So a cover on its way goes along
// by itself, slower and slower, and never says it is there: `Guess`. The first position it reports on the way ends
// that.
//
// What it knows: positions of 0 to 100, time, and who holds the handle. What it does not know: LVGL, an entity, which
// way the cover closes. What proves it: tests/test_cover_motion.cpp.
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace cover_motion {

// A spring between 0 and 100 that stops at both ends. `stiffness` per second; damping 1 never passes its goal.
constexpr float STEP = 0.008f;  // fine enough that the stiffest one does not pass its goal
struct Spring {
  float value = 0, velocity = 0;
  bool jump(float to) {
    velocity = 0;
    if (value == to) return false;
    value = to;
    return true;
  }
  bool move(float goal, float dt, float stiffness = 7, float damping = 1) {
    if (std::fabs(goal - value) < 0.05f && std::fabs(velocity) < 0.5f) return jump(goal);
    for (float left = dt; left > 0; left -= STEP) {
      const float step = std::min(STEP, left);
      velocity += (stiffness * stiffness * (goal - value) - 2 * damping * stiffness * velocity) * step;
      value += velocity * step;
      if (value < 0 || value > 100) {
        value = std::clamp(value, 0.0f, 100.0f);
        velocity = 0;
      }
    }
    return true;
  }
};

constexpr float FOLLOW = 7, RETURN = 30, SWIPE = 22;

// A curtain that moves drags its hem behind it and swings out when it stops: a speed that fades and a phase that runs
// with it. `velocity` in percent per frame of a sixtieth of a second, as Home Assistant's.
struct Wave {
  float velocity = 0, phase = 0, position = 0;
  void rest(float at) {
    position = at;
    velocity = 0;
  }
  bool move(float to, float dt) {
    const float frames = std::max(0.01f, dt * 60), keep = std::pow(0.9f, frames), now = (to - position) / frames;
    velocity = velocity * keep + now * (1 - keep);
    if (std::fabs(velocity) < 0.015f && std::fabs(now) < 0.001f) velocity = 0;
    position = to;
    if (velocity == 0) return false;
    phase += (0.06f + std::fabs(velocity) * 0.03f) * frames;
    if (phase > 6283) phase -= 6283;
    return true;
  }
};

// Where a cover on its way will be about now, for as long as it does not say so itself.
constexpr float PACE = 10;  // seconds: after this long it is two thirds of the way
constexpr float SHORT = 4;  // it waits this far before the end: only Home Assistant says it is there
struct Guess {
  float at = NAN, seen = NAN;  // the place, and the position last reported
  int way = 0;                 // +1 opening, -1 closing, 0 not on its way
  bool told = false;           // it reports positions on its way: those count
  void forget() { *this = Guess(); }
  // The place to draw: `real` as reported, `heading` as reported, `end` where it goes.
  float step(float real, int heading, float end, float dt) {
    if (!heading || !std::isfinite(real)) {
      forget();
      seen = real;
      return real;
    }
    if (heading != way) {
      // Setting off with a place other than where it stood is a report on the way.
      *this = Guess{std::isfinite(at) ? at : real, real, heading, std::isfinite(seen) && real != seen};
    } else if (real != seen) {
      seen = real;
      told = true;
    }
    if (!told && (end - at) * way > SHORT) at += (end - at) * (1 - std::exp(-dt / PACE));
    // A report from behind the guess does not take the cover back: it waits there until the reports catch up.
    if (told && (real - at) * way > 0) at = real;
    return at;
  }
};

struct Motion {
  // What the caller says.
  float real = NAN;    // where Home Assistant says it is, NAN while it does not say
  float asked = NAN;   // where it was sent and is not yet, NAN when nothing is asked
  int heading = 0;     // the way Home Assistant says it goes now: +1 opening, -1 closing, 0 it stands
  float finger = NAN;  // where the finger holds the handle, NAN without one
  bool swipe = false;  // the finger pulls at a cover that only opens and closes: the handle gives way slowly
  // What is drawn.
  Spring cover, handle;
  Wave wave;
  float drawn = 0;

  bool known() const { return std::isfinite(real); }
  bool held() const { return std::isfinite(finger); }
  bool waiting() const { return std::isfinite(asked); }
  // Where the handle is going, and so where a drag starts from.
  float goal() const { return held() ? finger : waiting() ? asked : known() ? real : handle.value; }
  // Stand as the caller says, without a way to it: a card just built, a page that was off the glass.
  void settle() {
    guess_.forget();
    guess_.seen = real;
    cover.jump(known() ? real : cover.value);
    drawn = held() ? finger : cover.value;
    handle.jump(goal());
    wave.rest(drawn);
    cover_to_ = handle_to_ = Phase::FOLLOWS;
  }
  // One step of `dt` seconds; whether anything moved.
  bool step(float dt) {
    dt = std::clamp(dt, 0.001f, 0.1f);
    const float goes = guess_.step(real, heading, waiting() ? asked : heading > 0 ? 100 : 0, dt);
    bool moved = known() && cover.move(goes, dt);
    // The handle.
    const Phase before = handle_to_;
    if (held()) handle_to_ = Phase::HELD;
    else if (waiting()) handle_to_ = Phase::ASKED;
    else if ((before == Phase::ASKED || before == Phase::HELD || before == Phase::RETURNS) &&
             std::fabs(handle.value - cover.value) > 0.5f)
      handle_to_ = Phase::RETURNS;
    else handle_to_ = Phase::FOLLOWS;
    switch (handle_to_) {
      case Phase::HELD: moved = (swipe ? handle.move(finger, dt, SWIPE, 0.8f) : handle.jump(finger)) || moved; break;
      case Phase::ASKED: moved = handle.move(asked, dt) || moved; break;
      case Phase::RETURNS: moved = handle.move(cover.value, dt, RETURN) || moved; break;
      default: moved = handle.jump(cover.value) || moved; break;
    }
    // The cover: with the finger, back to where it is, or where it is.
    const float stood = drawn;
    if (held()) {
      cover_to_ = Phase::HELD;
      drawn = handle.value;
      back_.jump(drawn);
    } else if (cover_to_ != Phase::FOLLOWS && std::fabs(drawn - cover.value) > 0.5f) {
      cover_to_ = Phase::RETURNS;
      back_.move(cover.value, dt, RETURN);
      drawn = back_.value;
    } else {
      cover_to_ = Phase::FOLLOWS;
      drawn = cover.value;
    }
    if (drawn != stood) moved = true;
    return wave.move(drawn, dt) || moved;
  }
  // Whether the handle and the cover stand far enough apart to show where it goes.
  bool apart() const { return std::fabs(handle.value - drawn) > 1; }

 private:
  enum class Phase : uint8_t { FOLLOWS, HELD, ASKED, RETURNS };
  Phase handle_to_ = Phase::FOLLOWS, cover_to_ = Phase::FOLLOWS;
  Spring back_;
  Guess guess_;
};

// A finger on a cover. It takes the handle where that stands and moves it along, so nothing jumps under it; a finger
// that never moved is a tap, which sends the cover to the place it touched. A cover that only opens and closes is
// pulled: it gives way slowly, and lets go past the middle, where Home Assistant's opens or closes on release.
struct Finger {
  enum class End : uint8_t { NOTHING, SET, OPEN, CLOSE };
  struct Result {
    End end = End::NOTHING;
    int position = 0;
  };
  bool down = false, dragging = false, can_set = true;
  float start = 0, from = 0;  // the handle's place, and the finger's, when it landed (both positions, 0 to 100)
  float pulled = 0;           // how far an open-and-close cover was pulled towards its other end

  // `at`: the position under the finger. `known`: whether the cover says where it is; one that does not is taken at
  // the finger itself.
  void land(const Motion &m, float at, bool sets) {
    down = true;
    dragging = false;
    can_set = sets;
    pulled = 0;
    from = at;
    start = !sets || m.known() || m.waiting() ? m.goal() : at;
  }
  bool closing() const { return start >= 50; }
  static float give(float distance) { return 20.0f * (1 - std::exp(-std::max(0.0f, distance) / 30)); }
  // The finger moved to `at`, far enough to be a drag; the place it holds the handle at.
  float drag(float at) {
    dragging = true;
    if (can_set) return std::round(std::clamp(start + at - from, 0.0f, 100.0f));
    pulled = (at - from) * (closing() ? -1 : 1);
    const float way = pulled > 50 ? 100 - give(100 - pulled) : give(pulled);
    return closing() ? 100 - way : way;
  }
  // It left the glass at `at`.
  Result lift(const Motion &m, float at) {
    Result r;
    if (!down) return r;
    down = false;
    if (can_set) {
      r.end = End::SET;
      r.position = static_cast<int>(std::lround(std::clamp(dragging ? m.finger : at, 0.0f, 100.0f)));
      if (dragging && !m.held()) r.end = End::NOTHING;
    } else if (dragging ? pulled > 50 : (at >= 50) != closing()) {
      r.end = closing() ? End::CLOSE : End::OPEN;
    }
    return r;
  }
  void cancel() { down = dragging = false; }
};

}  // namespace cover_motion
