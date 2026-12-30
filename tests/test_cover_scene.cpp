// A cover drawn as a window (cover_scene.h): what stands where, and that a frame shows it.
#include "components/smart_display/cover_scene.h"
#include <cassert>
#include <cstdio>
#include <set>

using namespace cover_scene;
using namespace cover_look;

static Spec spec(Kind k, Way w, int width, int height, float mm, bool real, Light light = DAY) {
  Spec s;
  s.w = width; s.h = height; s.mm = mm; s.kind = k; s.way = w; s.real = real; s.light = light; s.radius = 12; s.ground = 0xFFFFFF;
  s.colors = {0x7CC0F2, 0xDDF1FD, 0xC3E2BA, 0xA3CF96, 0xFFF3C4, 0xFFFFFF, 0xE4E3E1, 0xFAFAF9, 0xCACBD2, 0x5E4580, 0x926BC7, 0xA98BD6, 0xF5F5F5, 0xCFCBC4, 0xFFC978, 0x4A535B, 0x6F7A84, 0xA9B2BA};
  return s;
}
static bool purple(uint16_t p) { const int r = p >> 11, g = (p >> 5 & 63) / 2, b = p & 31; return b > g + 4 && r > g + 1; }
struct Painted { Scene scene; roomy::List<uint16_t> px; };
static void paint(Painted &p, const Spec &s, Moment m) {
  // A margin on both sides of the memory: a pixel written outside the picture would show here.
  assert(p.scene.build(s));
  p.px.assign(size_t(s.w) * s.h + 2 * s.w, 0xABCD);
  p.scene.paint(p.px.data() + s.w, m);
  for (int i = 0; i < s.w; ++i) assert(p.px[i] == 0xABCD && p.px[p.px.size() - 1 - i] == 0xABCD);
}

int main() {
  { Scene s; assert(!s.build(spec(CURTAIN, SIDES, 9, 9, 5, false)) && !s.build(spec(SHADE, DOWN, 300, 20, 6, true))); }  // too small to be one
  struct Size { int w, h; float mm; };
  const Size sizes[] = {{60, 40, 5.7f}, {130, 64, 5.7f}, {161, 97, 6.8f}, {408, 204, 6.8f}, {200, 420, 8.7f}, {1100, 480, 5.96f}};
  struct Closing { Kind kind; Way way; };
  const Closing closings[] = {{CURTAIN, SIDES}, {CURTAIN, LEFT}, {CURTAIN, RIGHT}, {GATE, SIDES}, {GATE, LEFT}, {GATE, RIGHT}, {SHADE, DOWN}, {SHADE, UP},
                              {BLIND, DOWN}, {BLIND, UP}, {SHUTTER, DOWN}, {SHUTTER, UP}, {AWNING, DOWN}, {GARAGE, DOWN}, {PANEL, DOWN}, {PANEL, LEFT},
                              {CASEMENT, DOWN}, {CASEMENT, UP}, {CASEMENT, LEFT}, {CASEMENT, RIGHT}, {CASEMENT, SIDES}};
  // Every kind, side, size, style, light and moment draws inside its picture, also past its ends and while it swings.
  for (const auto &z : sizes) for (const auto &c : closings) for (bool real : {false, true}) {
    Painted p;
    for (const Moment &m : {Moment{0, 0, 0, 0}, Moment{0.37f, 60, 0, 0}, Moment{1, 100, 0, 0}, Moment{0.5f, 10, 4, 2}, Moment{0.9f, 10, -4, 5}, Moment{-1, -5, 0, 0}, Moment{2, 400, 0, 0}})
      paint(p, spec(c.kind, c.way, z.w, z.h, z.mm, real, real ? NIGHT : DUSK), m);
    if (z.w > 100) {
      // The edge runs the way the cover closes, and stays on the picture.
      const auto &t = p.scene.at.track;
      const bool back = c.way == RIGHT || c.way == UP;
      assert(back ? t.shut < t.open : t.shut > t.open);
      for (float e : {t.edge(0), t.edge(1)}) assert(e >= 0 && e <= t.length);
      assert(p.scene.at.glass.w > 10 && p.scene.at.glass.h > 10 && p.scene.at.frame.right() <= z.w + 0.5f && p.scene.at.frame.bottom() <= z.h + 0.5f);
    }
  }
  // The cloth is where the handle says its edge is: covered before it, the view after it.
  {
    Painted p;
    const auto s = spec(CURTAIN, SIDES, 408, 204, 6.8f, false);
    for (float shut : {0.0f, 0.25f, 0.6f, 0.9f}) {
      paint(p, s, {shut, 40, 0, 0});
      const uint16_t *row = p.px.data() + 408 + 100 * 408;
      const int edge = int(p.scene.at.track.edge(shut));
      assert(purple(row[edge - 4]) && !purple(row[edge + 4]) && purple(row[407 - edge + 4]) && !purple(row[407 - edge - 4]));
    }
    paint(p, s, {1, 40, 0, 0});
    const uint16_t *row = p.px.data() + 408 + 100 * 408;
    for (int x = 20; x < 388; ++x) assert(purple(row[x]));  // shut, the halves meet without a gap
  }
  for (Way w : {DOWN, UP}) {
    Painted p;
    paint(p, spec(SHADE, w, 408, 204, 6.8f, false), {0.5f, 40, 0, 0});
    const int edge = int(p.scene.at.track.edge(0.5f)), in = w == DOWN ? -10 : 10;
    assert(purple(p.px[408 + size_t(edge + in) * 408 + 90]) && !purple(p.px[408 + size_t(edge - in) * 408 + 90]));
  }
  // A window's sash is where the handle says: its wood at the edge, the open air untouched past it, and more of that the
  // further it is open. Nothing of the wall moves, and the room is as light with it shut.
  for (Way w : {DOWN, UP, LEFT, RIGHT, SIDES}) for (bool real : {false, true}) {
    auto s = spec(CASEMENT, w, 408, 204, 6.8f, real);
    s.colors.cloth_dark = 0x5E4580; s.colors.cloth = 0x926BC7; s.colors.cloth_light = 0xA98BD6;
    long before = -1;
    for (float shut : {1.0f, 0.75f, 0.5f, 0.25f, 0.0f}) {
      Painted p;
      paint(p, s, {shut, 40, 0, 0});
      const uint16_t *px = p.px.data() + s.w, *back = p.scene.back();
      const auto &g = p.scene.at;
      const bool lies = across(w);
      const int edge = int(g.track.edge(shut)), middle = int(g.middle);
      assert(purple(lies ? px[size_t(middle) * s.w + edge] : px[size_t(edge) * s.w + middle]));
      long air = 0;
      for (int y = 0; y < s.h; ++y) for (int x = 0; x < s.w; ++x) {
        const size_t i = size_t(y) * s.w + x;
        const bool glass = x >= int(g.glass.x) && x < std::ceil(g.glass.right()) && y >= int(g.glass.y) && y < std::ceil(g.glass.bottom());
        if (glass) air += px[i] == back[i];
        else if (!real || (x > 12 && x < s.w - 12)) assert(px[i] == back[i]);
      }
      assert(air > before);
      before = air;
    }
    assert(before > long(s.w) * s.h / 5);  // wide open, a good part of the picture is open air
  }
  // It has no rings, whichever way it closes.
  {
    Scene s;
    float x[40];
    assert(s.build(spec(CASEMENT, SIDES, 408, 204, 6.8f, false)) && s.rings(0.7f, x, 40) == 0);
  }
  // Slats let the view through the more they stand open, in the window beside the blind as well.
  for (bool alone : {false, true}) {
    int before = 1 << 30;
    for (float tilt : {0.0f, 30.0f, 60.0f, 100.0f}) {
      Painted p;
      auto s = spec(BLIND, DOWN, 300, 200, 6.8f, false);
      s.slats = alone;
      paint(p, s, {1, tilt, 0, 0});
      int cover = 0;
      for (auto c : p.px) cover += purple(c);
      assert(cover < before);
      before = cover;
    }
  }
  // Slats alone, shut, close their window to its last row: drawn before another sky and garden, no pixel of the glass
  // changes, between them or under the lowest.
  for (const auto &z : sizes) if (z.w > 100) for (bool real : {false, true}) {
    Painted a, b;
    auto s = spec(BLIND, DOWN, z.w, z.h, z.mm, real);
    s.slats = true;
    paint(a, s, {1, 0, 0, 0});
    s.colors.high = 0x202020; s.colors.low = 0x505050; s.colors.far = 0x808080; s.colors.near = 0xB0B0B0; s.colors.orb = 0x303030; s.colors.cloud = 0x404040;
    paint(b, s, {1, 0, 0, 0});
    const auto &g = a.scene.at.glass;
    for (int y = int(std::ceil(g.y)); y < int(g.bottom()); ++y) for (int x = int(std::ceil(g.x)); x < int(g.right()); ++x) {
      const size_t i = size_t(s.w) + size_t(y) * s.w + x;
      if (a.px[i] != b.px[i]) { std::printf("slats %dx%d real %d: %d,%d of the glass shows the view\n", z.w, z.h, real, x, y); assert(false); }
    }
  }
  // A room with its curtains shut is darker, and not at night, when its lamp is on.
  for (Light l : {DAY, NIGHT}) {
    Painted open, shut;
    const auto s = spec(CURTAIN, SIDES, 408, 204, 6.8f, true, l);
    paint(open, s, {0, 40, 0, 0}); paint(shut, s, {1, 40, 0, 0});
    auto green = [](const Painted &p) { long sum = 0; for (int x = 40; x < 360; ++x) sum += p.px[408 + 6 * 408 + x] >> 5 & 63; return sum; };  // the wall over the rod
    assert(l == DAY ? green(shut) < green(open) * 92 / 100 : green(shut) == green(open));
  }
  // A grey wall stays grey as the room darkens: its green never runs away from its red and blue.
  {
    Painted p;
    const auto s = spec(CURTAIN, SIDES, 408, 204, 6.8f, true);
    for (float shut = 0; shut <= 1; shut += 0.1f) {
      paint(p, s, {shut, 40, 0, 0});
      long r = 0, g = 0, b = 0;
      for (int y = 2; y < 8; ++y) for (int x = 40; x < 360; ++x) { const auto c = p.px[408 + size_t(y) * 408 + x]; r += (c >> 11) * 255 / 31; g += (c >> 5 & 63) * 255 / 63; b += (c & 31) * 255 / 31; }
      const double n = 6 * 320.0;
      if (std::fabs(g / n - (r + b) / 2.0 / n) > 4) { std::printf("%.1f: %.1f %.1f %.1f\n", shut, r / n, g / n, b / n); assert(false); }
    }
  }
  // A glass is drawn in strips, and only what changed: whatever part is asked for is, pixel for pixel, that part of the
  // whole, and nothing beside it is written. What the cloth hides is not painted first, so a hole would show here.
  for (const auto &c : closings) for (bool real : {false, true}) for (const auto &m : {Moment{0, 40, 0, 0}, Moment{0.37f, 70, 0.9f, 2}, Moment{0.8f, 20, -1.2f, 5}, Moment{1, 0, 0, 0}, Moment{0.6f, 40, 0.7f, 1, true}}) {
    Painted p;
    const auto s = spec(c.kind, c.way, 161, 97, 6.8f, real);
    paint(p, s, m);
    const uint16_t *whole = p.px.data() + s.w;
    for (int strip : {7, 40, 97}) for (int column : {13, 90, 161}) {
      std::vector<uint16_t> seen(size_t(s.w) * s.h, 0xABCD);
      for (int y = 0; y < s.h; y += strip) for (int x = 0; x < s.w; x += column) {
        const int x1 = std::min(s.w, x + column), y1 = std::min(s.h, y + strip), wide = x1 - x + 4;
        std::vector<uint16_t> part(size_t(wide) * (y1 - y + 2), 0xABCD);
        p.scene.paint(Into{part.data() + wide + 2, wide, x, y, x1, y1}, m);
        for (int i = 0; i < int(part.size()); ++i) {
          const int px = i % wide - 2, py = i / wide - 1;
          if (px < 0 || py < 0 || px >= x1 - x || py >= y1 - y) { assert(part[i] == 0xABCD); continue; }
          seen[size_t(py + y) * s.w + px + x] = part[i];
        }
      }
      for (size_t i = 0; i < seen.size(); ++i) if (seen[i] != whole[i]) {
        std::printf("kind %d way %d real %d covered %.2f strip %d by %d: pixel %zu,%zu\n", c.kind, c.way, real, m.covered, strip, column, i % s.w, i / s.w);
        assert(false);
      }
    }
  }
  // Drawn quickly, while it moves, a curtain looks the same: no pixel far from where it is at rest.
  for (bool real : {false, true}) {
    Painted fine, quick;
    const auto s = spec(CURTAIN, SIDES, 1100, 480, 5.96f, real);
    paint(fine, s, {0.6f, 40, 0, 0});
    paint(quick, s, {0.6f, 40, 0, 0, true});
    long apart = 0, most = 0;
    for (size_t i = 0; i < fine.px.size(); ++i) {
      const long d = std::abs((fine.px[i] >> 5 & 63) - (quick.px[i] >> 5 & 63));
      apart += d; most = std::max(most, d);
    }
    assert(most <= 6 && apart < long(fine.px.size()) / 4);
  }
  // The card's colour changed under a finger: the pixels that are the card follow.
  {
    Painted p;
    auto s = spec(CURTAIN, SIDES, 408, 204, 6.8f, false);
    paint(p, s, {0.5f, 40, 0, 0});
    p.scene.reground(0xE0E0E0);
    p.scene.paint(p.px.data() + 408, {0.5f, 40, 0, 0});
    assert(p.px[408 + 60 * 408 + 1] == bare(rgb(0xE0E0E0)));
  }
  // The rings hang where the cloth is, and none where it is gathered too tight for them.
  {
    Scene s;
    assert(s.build(spec(CURTAIN, SIDES, 408, 204, 6.8f, false)));
    float x[40];
    const int n = s.rings(0.7f, x, 40);
    assert(n == 2 * s.at.folds);
    const float edge = s.at.track.edge(0.7f);
    for (int i = 0; i < n; ++i) assert(x[i] < edge || x[i] > 408 - edge);
  }
}
