// The camera's panel plan (camera_controls.h, module camera_controls): on every shape of glass the picture keeps a room
// of its own that no part of the panel lies in (a live picture is written past LVGL), the pad and the list stay inside
// the panel, and a finger finds every part at least touch_min large. And the zoom's steps.
#include <cassert>
#include <cstdio>
#include "../components/smart_display/camera_controls.h"

using namespace camera_controls;

namespace {
bool inside(const Rect &in, const Rect &out) {
  return in.x >= out.x && in.y >= out.y && in.x + in.w <= out.x + out.w && in.y + in.h <= out.y + out.h;
}
bool apart(const Rect &a, const Rect &b) {
  return a.x + a.w <= b.x || b.x + b.w <= a.x || a.y + a.h <= b.y || b.y + b.h <= a.y;
}
Metrics glass(int w, int h, int dpi) {
  const auto mm = [dpi](int n) { return (dpi * n + 12) / 25; };
  Metrics m;
  m.width = w; m.height = h; m.top = mm(13); m.margin = mm(2); m.gap = mm(1) + 2;
  m.touch = mm(7); m.row = std::max(mm(7), mm(9)); m.mm40 = mm(40); m.mm56 = mm(56);
  m.pad_least = std::max(mm(22), 3 * mm(7));
  return m;
}
Data reolink() {
  Data d;
  d.move = {"button.up", "button.down", "button.left", "button.right"};
  d.stop = "button.stop";
  d.home = "button.home";
  d.zoom = "number.zoom"; d.zoom_min = 0; d.zoom_max = 32; d.zoom_step = 1; d.zoom_value = 8;
  d.switches.push_back({"switch.privacy", "privacy", "Privacy mode", false, Kind::PRIVACY});
  return d;
}
void check(const char *name, const Metrics &m, const Data &d) {
  const Plan p = plan(m, d);
  if (!p.fits) { std::printf("  %-22s no room: the picture alone\n", name); return; }
  const Rect glass{0, 0, m.width, m.height};
  assert(!p.picture.empty() && inside(p.picture, glass));
  assert(!p.panel.empty() && inside(p.panel, glass));
  assert(p.picture.y >= m.top);  // under the top bar
  assert(apart(p.picture, p.panel));
  assert(inside(p.list, p.panel) && p.list.h >= m.row * (main_rows(d) - (p.zoom.empty() ? 0 : 1)));
  if (!p.zoom.empty()) {  // the zoom beside the pad: inside the panel, apart from the pad and the rows
    assert(inside(p.zoom, p.panel) && apart(p.zoom, p.pad) && apart(p.zoom, p.list) && p.zoom.w >= m.touch && p.zoom.h >= 2 * m.touch);
  }
  if (d.can_move()) {
    assert(inside(p.pad, p.panel) && apart(p.pad, p.list));
    assert(p.pad.w == p.pad.h && p.pad.w >= m.touch * 12 / 5);  // a quarter of the disc wider than a finger
  }
  std::printf("  %-22s picture %4dx%-4d panel %s %4dx%-4d pad %3d list %4dx%d\n", name, p.picture.w, p.picture.h,
              p.beside ? "beside" : "under ", p.panel.w, p.panel.h, p.pad.w, p.list.w, p.list.h);
}
}  // namespace

int main() {
  const Data cam = reolink();
  Data still = cam;
  still.move = {};
  struct { const char *name; int w, h, dpi; } boards[] = {
      {"10.1 1280x800", 1280, 800, 149}, {"7 800x480", 800, 480, 133}, {"4 480x480", 480, 480, 170},
      {"4.3 800x480", 800, 480, 217},   {"4.3 480x800", 480, 800, 217}, {"10.1 800x1280", 800, 1280, 149},
      {"5 1024x600", 1024, 600, 236},   {"3.5 480x320", 480, 320, 165}};
  // Every board that streams or shows pictures has room for it; a glass smaller than 3.5 inches says it has none.
  for (const auto &b : boards) if (b.w * b.h >= 480 * 400 && !plan(glass(b.w, b.h, b.dpi), cam).fits) { std::printf("no room on %s\n", b.name); assert(false); }
  check("2.8 320x240", glass(320, 240, 133), cam);  // no board of this size shows pictures; whatever it plans, it holds
  for (const auto &b : boards) {
    check(b.name, glass(b.w, b.h, b.dpi), cam);
    check(b.name, glass(b.w, b.h, b.dpi), still);
  }
  // A low glass whose finger is large (the Waveshare 4.3 inch): the zoom stands beside the pad, the privacy row stays.
  Metrics low = glass(800, 480, 217);
  low.touch = low.row = 78;
  low.pad_least = 3 * 78;
  const Plan lp = plan(low, cam);
  assert(lp.fits && !lp.zoom.empty());
  check("4.3 800x480, fat finger", low, cam);
  // Lying down the panel stands beside the picture, square and standing up under it.
  assert(plan(glass(1280, 800, 149), cam).beside);
  assert(!plan(glass(480, 480, 170), cam).beside);
  assert(!plan(glass(480, 800, 217), cam).beside);
  // The zoom: a key moves a step and stops at the ends; the bar lands on a step.
  Data z = cam;
  assert(zoom_next(z, 1) == 9 && zoom_next(z, -1) == 7);
  z.zoom_value = 32;
  assert(zoom_next(z, 1) == 32);
  assert(zoom_at(z, 0) == 0 && zoom_at(z, 1000) == 32 && zoom_at(z, 500) == 16 && zoom_at(z, 510) == 16);
  assert(number_text(16, 1) == "16" && number_text(2.5f, 0.5f) == "2.5");
  // A camera that holds (a stop) turns while held; one without moves a step a press.
  Data step = cam;
  step.stop.clear();
  assert(cam.held() && !step.held());
  assert(cam.has_privacy() && rows_of(cam) == 2);
  std::puts("camera controls: ok");
  return 0;
}
