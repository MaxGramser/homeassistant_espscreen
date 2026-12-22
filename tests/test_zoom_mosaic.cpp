// The picture of a Zoom meeting (bridges/zoom/mosaic.h): where people stand and what is drawn there.
#include <cassert>
#include <cstdio>
#include "../bridges/zoom/mosaic.h"
using namespace mosaic;

static Frame flat(int w, int h, uint8_t y) { Frame f{w, h, std::vector<uint8_t>(w * h * 3 / 2, 90)}; std::fill_n(f.yuv.begin(), w * h, y); return f; }

int main() {
  for (int n = 1; n <= MOST; n++) {
    auto all = places(n);
    assert((int) all.size() == n);
    for (auto &b : all) {
      assert(b.x >= 0 && b.y >= 0 && b.x + b.w <= W && b.y + b.h <= H);
      assert(b.x % 2 == 0 && b.y % 2 == 0 && b.w % 2 == 0 && b.h % 2 == 0);
      if (n > 1) assert(b.x >= 2 && b.y >= 2 && b.x + b.w + 2 <= W && b.y + b.h + 2 <= H);  // the rim fits
      for (auto &o : all) assert(&o == &b || b.x + b.w <= o.x || o.x + o.w <= b.x || b.y + b.h <= o.y || o.y + o.h <= b.y);
    }
  }
  assert(places(3)[2].x == (W - places(3)[2].w) / 4 * 2);  // the third one in the middle

  Canvas c;
  auto wide = flat(640, 360, 200), tall = flat(180, 320, 200);
  c.draw({{&wide}});
  assert(c.y()[0] == 200 && c.y()[W * H - 1] == 200 && c.u()[0] == 90);
  c.draw({{&tall}});                                        // alone: whole, dark beside it
  assert(c.y()[H / 2 * W] == GROUND && c.y()[H / 2 * W + W / 2] == 200);
  Person speaks{&tall};
  speaks.speaks = true;
  c.draw({speaks, {nullptr}, {&wide}, {&tall}, {}});        // a grid: cut to fill, a rim, a plain place without a camera
  auto p = places(5);
  assert(c.y()[p[0].y * W + p[0].x] == 200 && c.y()[(p[0].y - 1) * W + p[0].x] == RIM_INK);
  assert(c.y()[(p[1].y + 9) * W + p[1].x + 9] == EMPTY);
  for (int n = 0; n <= BESIDE; n++) {                       // a shared screen, whole and uncovered, the people beside it
    auto s = share_places(n);
    assert((int) s.size() == n + 1);
    for (auto &b : s) {
      assert(b.x >= 0 && b.y >= 2 * (n > 0) && b.x + b.w <= SHARE_W && b.y + b.h <= SHARE_H && b.x % 2 == 0 && b.y % 2 == 0);
      assert(&b == &s[0] || b.x >= s[0].x + s[0].w + 2);
    }
  }
  auto share = flat(1920, 1080, 220), slide = flat(1024, 768, 220);
  c.draw({{&wide}}, &share);
  assert(c.W == SHARE_W && c.y()[SHARE_H / 2 * SHARE_W] == 220);
  c.draw({}, &slide);
  assert(c.y()[0] == GROUND && c.y()[SHARE_W / 2] == 220);
  c.draw({{&wide}});                                        // the share is over
  assert(c.W == W && c.y()[0] == 200);
  Mask big{900, 40, std::vector<uint8_t>(900 * 40, 255)};   // words never leave the picture
  c.draw({{&wide, &big, &big}, {nullptr, &big, &big}});
  c.draw({});
  // A finger finds whoever stands there, at every number of people, and nobody in the gaps.
  for (int share = 0; share < 2; share++) for (int n = share ? 0 : 1; n <= (share ? BESIDE : MOST); n++) {
    const auto all = share ? share_places(n) : places(n);
    const int w = share ? SHARE_W : W, h = share ? SHARE_H : H;
    for (size_t i = 0; i < all.size(); i++)
      assert(hit(n, share, (all[i].x + all[i].w / 2) * 1000 / w, (all[i].y + all[i].h / 2) * 1000 / h) == (int) i);
  }
  assert(hit(3, false, 2, 998) == -1 && hit(0, true, 999, 999) == 0);
  Mask label{20, 10, std::vector<uint8_t>(200, 255)};
  Person pinned{&wide, &label};
  c.draw({pinned});
  assert(c.y()[(H - 8) * W + 10] == 200);                   // alone in the meeting: no name over them
  pinned.pinned = true;
  c.draw({pinned});
  assert(c.y()[(H - 8) * W + 10] == INK);                   // pinned: their name stays
  puts("ok");
}
