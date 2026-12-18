#include "screen_text_en.h"
// clang++ -std=c++17 -Wall -Wextra -Werror -I. tests/test_climate_tile.cpp -o /tmp/test_climate_tile && /tmp/test_climate_tile
#include "../components/smart_display/climate_tile.h"
#include <cassert>
#include <cmath>
#include <cstdio>

using namespace climate_tile;

static int line(int size) { return (int) std::lround(size * 1.172); }
static Metrics metrics(int dpi) {
  Metrics m;
  m.large = ui::large();
  m.touch = std::max(ui::touch_min(), ui::px(m.large ? 48 : 34));
  m.gap = ui::px(m.large ? 8 : 4);
  const int setp = ui::px(m.large ? 64 : 40), watch = ui::px(m.large ? 38 : 22), control = ui::px(m.large ? 21 : 14);
  m.face_h = {line(setp), line(watch), line(control)};
  // "21.5°": four digits-ish at 0.56 em and the degree sign at 0.38.
  m.face_w = {(int) std::lround(setp * 2.35), (int) std::lround(watch * 2.35), (int) std::lround(control * 2.35)};
  // "-88.8°", the widest number, and "Now 88.8°" under it.
  m.most_w = {(int) std::lround(setp * 2.65), (int) std::lround(watch * 2.65), (int) std::lround(control * 2.65)};
  m.caption_h = line(ui::px(m.large ? 16 : 11));
  m.caption_w = ui::px(m.large ? 72 : 50);
  m.max_width = ui::control_max_width();
  (void) dpi;
  return m;
}
static bool inside(const Rect &r, int width, int top, int bottom) {
  return r.empty() || (r.x >= 0 && r.right() <= width && r.y >= top && r.bottom() <= bottom);
}
static bool apart(const Rect &a, const Rect &b) {
  return a.empty() || b.empty() || a.right() <= b.x || b.right() <= a.x || a.bottom() <= b.y || b.bottom() <= a.y;
}

static Layout check(const Metrics &m, int width, int top, int bottom, int modes, const char *what) {
  const Layout l = layout(m, width, top, bottom, modes);
  if (l.form == Form::none) { std::printf("  %-18s none\n", what); return l; }
  for (const Rect *r : {&l.stepper, &l.minus, &l.plus, &l.number, &l.caption_box, &l.bar}) assert(inside(*r, width, top, bottom));
  // The keys are a finger's size in the big form and fill the stepper's height less its inset in the row form.
  if (l.form == Form::big) assert(l.minus.h >= m.touch);
  else assert(l.minus.h == m.touch - 2 * m.inset() && l.stepper.h == m.touch);
  // - and + are each other's mirror: round, or a pill clearly wider than high that leaves the widest number its air.
  const int left = l.form == Form::big ? l.minus.x : l.stepper.x, right = l.form == Form::big ? l.plus.right() : l.stepper.right();
  assert(l.plus.w == l.minus.w && l.plus.h == l.minus.h && l.plus.y == l.minus.y && l.minus.x - left == right - l.plus.right());
  if (l.minus.w != l.minus.h) {
    assert(l.minus.w * 4 >= l.minus.h * 5);
    const int text = std::max(m.most_w[l.face], l.caption ? m.caption_w : 0);
    assert(l.plus.x - l.minus.right() >= text + 2 * m.air());
  }
  assert(l.minus.right() <= l.number.x && l.number.right() <= l.plus.x);
  assert(l.number.w >= m.face_w[l.face]);
  assert(apart(l.minus, l.plus) && apart(l.number, l.bar) && apart(l.minus, l.bar) && apart(l.plus, l.bar));
  if (l.caption) assert(l.caption_box.y == l.number.bottom() && apart(l.caption_box, l.bar));
  if (!l.bar.empty()) {
    assert(l.room >= 2 && l.room <= modes);
    const auto seg = segments(m, l.bar, l.room);
    for (int i = 0; i < l.room; ++i) {
      assert(seg[i].w >= m.touch - 2 * m.inset() && seg[i].x >= l.bar.x && seg[i].right() <= l.bar.right());
      if (i) assert(seg[i].x == seg[i - 1].right());
    }
    if (l.form == Form::row) assert(l.stepper.right() + m.gap <= l.bar.x || l.stepper.bottom() + m.gap <= l.bar.y);
  } else {
    assert(l.room == 0);
  }
  std::printf("  %-18s %s face %d%s, %d segments\n", what, l.form == Form::big ? "big" : "row", l.face, l.caption ? " + now" : "", l.room);
  return l;
}

int main() {
  struct Board { const char *name; int dpi; const char *look; int w, h11, h12, h22; };
  // Content of a square (2 x 2) and a tall (1 x 2) card: width, and the room under the head as tall_tile gives it.
  const Board boards[] = {
      {"CYD 2.8", 143, "compact", 286, 52, 50, 50},
      {"Waveshare 3.5", 165, "standard", 424, 58, 120, 120},
      {"Guition 4", 170, "standard", 424, 108, 142, 142},
      {"Waveshare 4.3", 217, "standard", 478, 95, 104, 104},
      {"Waveshare 7", 133, "standard", 360, 85, 110, 110},
      {"Guition 10.1", 149, "standard", 470, 162, 256, 256},
  };
  for (const Board &b : boards) {
    ui::configure(b.dpi, b.look);
    const Metrics m = metrics(b.dpi);
    std::printf("%s\n", b.name);
    const Layout square = check(m, b.w, 60, 60 + b.h22, 5, "2x2 airco");
    assert(square.form != Form::none);
    // An airco's bar shows heat and cool at least.
    assert(square.room >= 2);
    check(m, b.w, 60, 60 + b.h22, 0, "2x2 setpoint only");
    const Layout tall = check(m, b.w / 2 - 6, 60, 60 + b.h12, 5, "1x2 airco");
    if (b.h12 >= 2 * m.touch + m.gap) assert(tall.room >= 2);
    if (b.h22 >= 140) assert(square.form == Form::big);
  }
  // A 4.3-inch standing up, one column of five rows, its thermostat two rows high: with one page the room under the head
  // is 171 px, and with more pages the page bar leaves 154. Both hold the same form: the number in the same face with its
  // line, the same keys and as many modes; only the air over the bar is less.
  ui::configure(217, "standard");
  Metrics phone = metrics(217);
  phone.touch = 61; phone.gap = 10; phone.face_h = {96, 57, 32}; phone.caption_h = 23;
  const Layout alone = check(phone, 416, 79, 79 + 171, 4, "1x2 one page"), paged = check(phone, 416, 79, 79 + 154, 4, "1x2 page bar");
  assert(alone.form == Form::big && paged.form == Form::big && paged.face == alone.face && paged.caption && alone.caption);
  assert(paged.room == alone.room && paged.minus.w == alone.minus.w && paged.bar.y - paged.number.bottom() >= phone.gap);
  // Beside a page bar a tile stays what it is without one, as near as its room allows (beside_bar): the air over the bar
  // gives, then the circle in the head by just what is missed.
  {
    auto under = [](int icon) { return icon + 10; };  // the head over the room, as tall_tile::layout puts it
    // The 4.3-inch standing up: the same number, line, keys and modes.
    const Layout same = beside_bar(phone, 416, 79, 79 + 154, 4, alone);
    assert(same.form == Form::big && same.face == alone.face && same.caption && same.room == alone.room);
    assert(head_icon(phone, 416, 79 + 154, 4, alone, 69, 50, under) == 69);  // nothing missed: the circle stays
    // Lying down, two columns: large with one page, and with the bar the number still over its modes, its line gone.
    const Layout wide = layout(phone, 476, under(67), 230, 4);
    assert(wide.form == Form::big && wide.room == 4);
    const int icon = head_icon(phone, 476, 200, 4, wide, 67, 50, under);
    const Layout wide_bar = beside_bar(phone, 476, under(icon), 200, 4, wide);
    assert(icon < 67 && icon >= 50 && wide_bar.form == Form::big && wide_bar.face == wide.face && wide_bar.room == 4);
    // One column: a stepper over its modes, and with the bar they are still there.
    phone.face_w = {170, 101, 60};
    const Layout narrow = layout(phone, 216, under(67), 230, 4);
    const int small = head_icon(phone, 216, 200, 4, narrow, 67, 50, under);
    const Layout narrow_bar = beside_bar(phone, 216, under(small), 200, 4, narrow);
    assert(narrow.room >= 2 && narrow_bar.room == narrow.room && small > 50);
    // A larger number is kept in its size, with less air, before it steps down.
    Metrics roomy = phone; roomy.face_w = {170, 101, 60};
    const Layout tall = layout(roomy, 476, 79, 79 + 180, 4);
    assert(tall.face == 0 && beside_bar(roomy, 476, 79, 79 + 170, 4, tall).face == 0 && layout(roomy, 476, 79, 79 + 170, 4).face == 1);
  }
  // The - and + fill the room beside the widest number (ui::wide_key), and the number gives nothing for them.
  {
    phone.most_w = {220, 130, 78}; phone.caption_w = 90;
    const Layout wide = check(phone, 416, 79, 79 + 171, 4, "1x2 wide keys");
    assert(wide.minus.h == 70 && wide.minus.w == (416 - 130) / 2 - 2 * phone.gap && wide.face == alone.face && wide.number.y == alone.number.y);
    // Another number, the same keys: what is measured is the widest one.
    Metrics longer = phone; longer.face_w = {215, 126, 76};
    assert(layout(longer, 416, 79, 79 + 171, 4).minus.w == wide.minus.w);
    // The line under the number counts where it is the wider of the two.
    Metrics worded = phone; worded.caption_w = 150;
    assert(layout(worded, 416, 79, 79 + 171, 4).minus.w == wide.minus.w - 10);
    // Hardly more than round stays round.
    assert(ui::wide_key(130 + 2 * phone.air() + 2 * 87, 70, 130, phone.air()) == 70 && ui::wide_key(130 + 2 * phone.air() + 2 * 88, 70, 130, phone.air()) == 88);
    assert(ui::wide_key(100, 70, 130, phone.air()) == 70);
  }
  // Shorter than that, the row as before.
  assert(check(phone, 416, 79, 79 + 140, 4, "1x2 shorter").form == Form::row);
  // Too short for a finger: nothing, the card opens on a tap.
  ui::configure(170, "standard");
  assert(layout(metrics(170), 424, 0, 40, 5).form == Form::none);
  // Segments share the bar evenly.
  const auto seg = segments(metrics(170), {0, 0, 300, 48}, 3);
  assert(seg[0].w == seg[2].w && seg[2].right() <= 300);
  // The one rule for a mode bar (firmware 0.19.0): a finger per segment inside the inset, at most the modes there are,
  // none for fewer than two; a bar beside something is a finger per segment, one on its own the whole reach.
  const Metrics bar_m = metrics(170);
  const int in = bar_m.inset(), finger = bar_m.touch;
  assert(bar_room(bar_m, 6 * finger + 2 * in, 6) == 6 && bar_room(bar_m, 6 * finger + 2 * in - 1, 6) == 5);
  assert(bar_room(bar_m, 10 * finger, 4) == 4 && bar_room(bar_m, 10 * finger, 1) == 0);
  assert(bar_room(bar_m, 2 * finger + 2 * in - 1, 5) == 0);
  assert(bar_width(bar_m, 400, 3, false) == 3 * finger + 2 * in && bar_width(bar_m, 400, 3, true) == 400);
  assert(bar_width(bar_m, 400, 0, true) == 0);
  // The big form's bar holds what the rule gives for its reach.
  const auto big = layout(bar_m, 424, 0, 300, 5);
  assert(big.form == Form::big && big.room == bar_room(bar_m, big.bar.w, 5));
  std::printf("climate tile: all shapes sound\n");
  return 0;
}
