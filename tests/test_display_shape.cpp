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

  // Exact Waveshare 1.75 (466 x 466, compact look) home top-bar geometry:
  const auto ws_home = display_shape::home(w, h, 9, 67, 31, 34, 9, 9);
  assert(inside_circle(w, h, 9, ws_home.status));
  assert(inside_circle(w, h, 9, ws_home.heading));
  assert(inside_circle(w, h, 9, ws_home.grid));
  assert(inside_circle(w, h, 9, ws_home.footer));
  assert(ws_home.heading.y >= ws_home.status.y + ws_home.status.h);
  assert(ws_home.grid.y >= ws_home.heading.y + ws_home.heading.h);
  assert(ws_home.footer.y >= ws_home.grid.y + ws_home.grid.h);

  // Detail / overlay page geometry (e.g. RGB light card on 466 x 466):
  const auto det = display_shape::detail(w, h, edge, 61, 8);
  assert(inside_circle(w, h, edge, det.bar));
  assert(inside_circle(w, h, edge, det.body));
  assert(det.bar.w >= 240);
  assert(det.body.y >= det.bar.y + det.bar.h + 8);
  assert(det.body.y + det.body.h + det.bottom_pad == h);
  assert(det.bottom_pad > 0);

  std::puts("display_shape ok");
  return 0;
}
