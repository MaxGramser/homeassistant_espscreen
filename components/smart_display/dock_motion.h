#pragma once
// How the Dock answers a finger (module dock): where its pages come to rest after a flick or a drag, how they give at
// their ends, and how the patch behind the page on the glass glides to the next one. Distances, times and speeds alone;
// nothing of LVGL. tests/test_dock_motion.cpp runs it with a hand's own traces.
//
// The rules, after Apple's "Designing Fluid Interfaces" (WWDC 2018):
// - The pages follow the finger one to one, and the speed it lets go at decides where they go, not how far it came: a
//   short light flick is enough.
// - One flick is one part of the Dock further, never more, however hard it was.
// - A slow drag stops where the finger leaves it, on the nearest whole page.
// - Past an end the pages give less and less, and come back. Nothing overshoots.
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include "ui_scale.h"

namespace dock_motion {

// Where the finger was, for its speed when it lets go. The speed is that of the last moment, not of the last report:
// two reports close together say little, and a panel read seldom gives only a few.
class Trace {
 public:
  void start(uint32_t ms, int at) {
    count_ = 0;
    add(ms, at);
  }
  void add(uint32_t ms, int at) {
    if (count_ && last(0).ms == ms) {
      points_[(count_ - 1) % SIZE].at = at;
      return;
    }
    points_[count_ % SIZE] = {ms, at};
    ++count_;
  }
  // Pixels a second at `now`; 0 for a finger that lay still before it let go.
  int speed(uint32_t now) const {
    if (count_ < 2 || now - last(0).ms > RESTED_MS) return 0;
    const Point end = last(0);
    Point begin = last(1);
    for (uint32_t i = 2; i < std::min<uint32_t>(count_, SIZE); ++i) {
      if (end.ms - last(i).ms > WINDOW_MS) break;
      begin = last(i);
    }
    const auto took = static_cast<int>(end.ms - begin.ms);
    return took > RESTED_MS ? 0 : (end.at - begin.at) * 1000 / std::max(took, 1);
  }

 private:
  struct Point {
    uint32_t ms;
    int at;
  };
  static constexpr uint32_t SIZE = 8, WINDOW_MS = 80;
  static constexpr int RESTED_MS = 150;
  const Point &last(uint32_t back) const { return points_[(count_ - 1 - back) % SIZE]; }
  std::array<Point, SIZE> points_{};
  uint32_t count_ = 0;
};

// The way a finger goes before it is a drag and no tap: some 10 points on a phone.
inline int slack() { return ui::mm(2); }
// The speed from which letting go is a flick: 5 cm a second.
inline int flick_speed() { return ui::mm(50); }

struct Belt {
  int cell = 1, step = 1, most = 0;  // a page, the pages of one part, and how far the pages go
};

// The rest a place comes to: a whole page at the left edge, or either end.
inline int rest(const Belt &b, int at, int direction = 0) {
  if (at <= 0) return 0;
  if (at >= b.most) return b.most;
  const int pages = direction > 0   ? (at + b.cell - 1) / b.cell
                    : direction < 0 ? at / b.cell
                                    : (at + b.cell / 2) / b.cell;
  const int whole = pages * b.cell;
  // Never a sliver of the last page left over.
  return whole >= b.most || (!direction && b.most - at < whole - at) ? b.most : whole;
}

// Where the pages go when a finger lets go at `now`, having taken them at `start`, `speed` px a second (on positive).
inline int land(const Belt &b, int start, int now, int speed) {
  const int way = now - start;
  const int direction = speed > 0 ? 1 : -1;
  const bool flick = std::abs(speed) >= flick_speed() && (way == 0 || (way > 0) == (speed > 0));
  if (!flick) return rest(b, now);
  int to = start + direction * b.step * b.cell;
  // A long drag that ends in a flick goes on to the next page from where it is.
  if (direction * (now - to) > 0) to = now;
  // Less than a page left at an end: that end.
  if (direction > 0 && b.most - to < b.cell) return b.most;
  if (direction < 0 && to < b.cell) return 0;
  return rest(b, to, direction);
}

// The next part from where the pages are, for an arrow.
inline int leaf(const Belt &b, int now, int direction) { return land(b, now, now, direction * flick_speed()); }

// Past an end the pages come along less and less; never more than `room`.
inline int give(const Belt &b, int at, int room) {
  const auto soft = [room](int over) { return room > 0 ? over * 55 * room / (55 * over + 100 * room) : 0; };
  if (at < 0) return -soft(-at);
  if (at > b.most) return b.most + soft(at - b.most);
  return at;
}

// The least the pages move for page `index` to stand whole in a window of `window` px.
inline int reveal(const Belt &b, int now, int index, int window) {
  const int left = index * b.cell, right = left + b.cell;
  if (left < now) return rest(b, left, -1);
  if (right > now + window) return rest(b, right - window, 1);
  return now;
}

// The patch at `t` of `whole`, on its way: its leading side runs ahead a little, so it stretches as it goes, and both
// sides come to rest without passing their place.
struct Patch {
  int left = 0, right = 0;
};

inline Patch glide(const Patch &from, const Patch &to, int t, int whole) {
  if (t >= whole) return to;
  const float left = 1.0f - static_cast<float>(std::max(t, 0)) / static_cast<float>(whole);
  const float ahead = 1 - left * left * left, behind = 1 - left * left;
  const auto between = [](int a, int b, float part) { return a + static_cast<int>(static_cast<float>(b - a) * part); };
  const bool on = to.left >= from.left;
  return {between(from.left, to.left, on ? behind : ahead), between(from.right, to.right, on ? ahead : behind)};
}

// How even a movement reached the glass: the drawings of it, the time from the first to the last and the longest wait
// between two. A wait of more than two refreshes of the panel is what an eye takes for a hitch.
struct Pace {
  uint32_t first = 0, last = 0;
  int frames = 0;
  int longest = 0;
  int busy = 0, busiest = 0;  // of that time, what the drawing itself took, and its slowest
  void drawn(uint32_t now, int took = 0) {
    busy += took;
    busiest = std::max(busiest, took);
    if (frames++) longest = std::max(longest, static_cast<int>(now - last));
    else first = now;
    last = now;
  }
  int lasted() const { return static_cast<int>(last - first); }
  int a_second() const { return lasted() > 0 ? (frames - 1) * 1000 / lasted() : 0; }
};
}  // namespace dock_motion
