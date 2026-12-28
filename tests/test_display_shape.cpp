// The usable rectangles of circular glass (display_shape.h). Pure geometry:
// a band stays inside the circle, the workspace is the inscribed square, and
// the footer sits on a chord a finger can still reach.
#include "../components/smart_display/display_shape.h"

#include <cassert>
#include <cmath>
#include <cstdio>

static bool inside_circle(int width, int height, int edge,
                          const display_shape::Rect &r) {
  const int rad = display_shape::radius(width, height, edge);
  const int cx = width / 2, cy = height / 2;
  const int xs[2] = {r.x, r.x + r.w};
  const int ys[2] = {r.y, r.y + r.h};
  for (int x : xs) {
    for (int y : ys) {
      const int dx = x - cx, dy = y - cy;
      if (dx * dx + dy * dy > rad * rad) return false;
    }
  }
  return r.w > 0 && r.h > 0;
}

int main() {
  const int w = 466, h = 466, edge = 10;
  assert(display_shape::radius(w, h, edge) == 223);

  const auto mid = display_shape::band(w, h, edge, 220, 246);
  assert(mid.w > 400);
  assert(inside_circle(w, h, edge, mid));

  const auto top = display_shape::band(w, h, edge, 20, 50);
  assert(top.w < mid.w);
  assert(inside_circle(w, h, edge, top));

  const auto box = display_shape::workspace(w, h, edge);
  assert(box.w == box.h);
  assert(inside_circle(w, h, edge, box));

  const auto foot = display_shape::footer(w, h, edge, 74);
  assert(foot.h == 74 || foot.h > 0);
  assert(inside_circle(w, h, edge, foot));
  assert(foot.y + foot.h <= h);

  const auto home = display_shape::home(w, h, edge, 74, 22, 28, 8, 6);
  assert(inside_circle(w, h, edge, home.status));
  assert(inside_circle(w, h, edge, home.heading));
  assert(inside_circle(w, h, edge, home.grid));
  assert(inside_circle(w, h, edge, home.footer));
  assert(home.grid.y >= home.heading.y + home.heading.h);
  assert(home.footer.y >= home.grid.y + home.grid.h);

  std::puts("display_shape ok");
  return 0;
}
