// The Dock under a hand (components/smart_display/dock_motion.h): light flicks, hard ones, slow drags, a finger that
// rests before it lets go, panels that report often and seldom, and the patch that glides.
#include "components/smart_display/dock_motion.h"
#include <cassert>
#include <cmath>
#include <cstdio>

using namespace dock_motion;

// A hand's flick over `way` px in `ms`: slow at first, fastest as it lets go, reported every `every` ms.
static int flick_speed_of(int way, int ms, int every) {
  Trace t;
  t.start(1000, 0);
  for (int at = every; at < ms; at += every)
    t.add(1000 + at, int(std::lround(way * std::pow(double(at) / ms, 1.6))));
  t.add(1000 + ms, way);
  return t.speed(1000 + ms + every);
}

int main() {
  for (int dpi : {144, 149, 170, 217, 294}) {
    ui::configure(dpi, "standard");
    const Belt b{ui::mm(15), 4, ui::mm(15) * 9 - ui::mm(15) * 9 / 2};  // nine pages, four and a half in view
    for (int every : {8, 16, 33, 60}) {
      // A light flick of 6 mm in a tenth of a second goes one part on, and so does one of 3 cm.
      for (int way : {ui::mm(6), ui::mm(12), ui::mm(30)}) {
        const int v = flick_speed_of(way, 120, every);
        assert(v >= flick_speed());
        assert(land(b, 0, way, v) == 4 * b.cell || land(b, 0, way, v) == b.most);
        // Back the same, from the end.
        assert(land(b, b.most, b.most - way, -v) == 0);
      }
    }
    const Belt many{ui::mm(15), 4, ui::mm(15) * 20};
    // However hard, one part.
    assert(land(many, 0, ui::mm(20), ui::mm(3000)) == 4 * many.cell);
    assert(land(many, 8 * many.cell, 8 * many.cell - ui::mm(9), -ui::mm(900)) == 4 * many.cell);
    // A slow drag stays at the page it was brought to, and a little one goes back.
    assert(land(many, 0, 2 * many.cell + many.cell / 4, ui::mm(10)) == 2 * many.cell);
    assert(land(many, 0, many.cell / 4, ui::mm(10)) == 0);
    // A long drag that ends in a flick: the next page from there, not back.
    assert(land(many, 0, 5 * many.cell + 10, ui::mm(300)) == 6 * many.cell);
    // A flick against the way of the drag is a change of mind: it stops there.
    assert(land(many, 0, 2 * many.cell, -ui::mm(300)) == 2 * many.cell);
    // Past an end: it gives, less and less, never further than the room, and comes back.
    int before = 0;
    for (int over = 1; over < 1000; over += 9) {
      const int gave = -give(many, -over, ui::mm(12));
      assert(gave >= before && gave <= over && gave <= ui::mm(12));
      before = gave;
    }
    assert(land(many, 0, -ui::mm(5), -ui::mm(300)) == 0);
    assert(land(many, many.most, many.most + ui::mm(5), ui::mm(300)) == many.most);
    // The arrows, to both ends, and every page can be brought in view.
    int at = 0, taps = 0;
    while (at < many.most) at = leaf(many, at, 1), assert(++taps < 9);
    while (at > 0) at = leaf(many, at, -1), assert(++taps < 18);
    const int window = many.cell * 4 + many.cell / 2;
    const Belt view{many.cell, 4, many.cell * 20 - window};
    for (int from : {0, 3 * view.cell, view.most})
      for (int page = 0; page < 20; ++page) {
        const int to = reveal(view, from, page, window);
        assert(to >= 0 && to <= view.most && page * view.cell >= to && (page + 1) * view.cell <= to + window);
      }
  }
  // A finger that lay still before it let go is no flick, whether the panel went on reporting or not.
  Trace t;
  t.start(0, 0);
  for (int ms = 10; ms <= 100; ms += 10) t.add(ms, ms * 2);
  assert(t.speed(110) > 1500);
  assert(t.speed(400) == 0);
  for (int ms = 110; ms <= 300; ms += 10) t.add(ms, 200);
  assert(t.speed(310) == 0);
  Trace once;
  once.start(5, 80);
  assert(once.speed(9) == 0);
  once.add(5, 90);  // two reports in one millisecond
  assert(once.speed(9) == 0);
  // The patch: from its place to the next, never past it, stretching on the way, and there at the end.
  const Patch a{100, 180}, z{420, 500};
  for (auto [from, to] : {std::pair{a, z}, std::pair{z, a}}) {
    Patch last = from;
    for (int ms = 0; ms <= 300; ms += 5) {
      const Patch p = glide(from, to, ms, 280);
      assert(p.right - p.left >= 79 && p.left >= 100 && p.right <= 500);
      assert(to.left > from.left ? p.left >= last.left && p.right >= last.right
                                 : p.left <= last.left && p.right <= last.right);
      last = p;
    }
    assert(last.left == to.left && last.right == to.right);
  }
  {
    Pace pace;
    for (uint32_t at : {0xFFFFFFF0u, 0u, 16u, 66u, 82u}) pace.drawn(at);  // over the turn of the clock
    assert(pace.frames == 5 && pace.lasted() == 98 && pace.longest == 50 && pace.a_second() == 40);
    assert(Pace{}.a_second() == 0);
    pace.drawn(98u, 9);
    pace.drawn(114u, 7);
    assert(pace.busy == 16 && pace.busiest == 9);
  }
  std::puts("dock motion: ok");
}
