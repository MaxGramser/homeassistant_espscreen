// The kind, side and style of a cover (cover_look.h).
#include "components/smart_display/cover_look.h"
#include <cassert>

using namespace cover_look;

int main() {
  const Choice none;
  // By itself: Home Assistant's device class says the kind, the kind its side.
  assert(kind(none, "curtain") == CURTAIN && way(none, "curtain") == SIDES);
  assert(kind(none, "gate") == GATE && way(none, "gate") == LEFT);
  for (const char *c : {"shade", "blind", "shutter", "awning", "garage", "door", "window", "damper", ""}) assert(way(none, c) == DOWN);
  assert(kind(none, "window") == CASEMENT && kind(none, "door") == PANEL && kind(none, "") == PANEL);
  // The tile's own choice wins, where the kind can do it; another choice is as if it were not made.
  assert(way(choice_of("", "left", ""), "curtain") == LEFT && way(choice_of("", "right", ""), "curtain") == RIGHT);
  assert(way(choice_of("", "top", ""), "curtain") == SIDES && way(choice_of("", "left", ""), "garage") == DOWN);
  assert(way(choice_of("", "bottom", ""), "shade") == UP && way(choice_of("curtain", "", ""), "blind") == SIDES);
  assert(kind(choice_of("panel", "", ""), "curtain") == PANEL && way(choice_of("panel", "right", ""), "") == RIGHT);
  assert(choice_of("", "", "") == none && choice_of("rubbish", "rubbish", "rubbish") == none);
  // A window takes every side a plain panel has, so a tile that chose one while a window was a panel keeps it; and it
  // can still be the plain panel.
  for (const char *side : {"top", "bottom", "left", "right", "sides"}) {
    Way asked;
    assert(way_word(side, asked) && way(choice_of("", side, ""), "window") == asked && way(choice_of("window", side, ""), "") == asked);
  }
  assert(kind(choice_of("panel", "", ""), "window") == PANEL && kind(choice_of("window", "", ""), "door") == CASEMENT);

  // The style a glass starts with: ink its steps, a board without the module flat, every other a window. Real is a choice.
  Glass ink{false, true}, lite{true, false}, full{true, true};
  assert(usual_style(ink) == LEVEL && usual_style(lite) == FLAT && usual_style(full) == WINDOW);
  // Any of the three by choice, where the glass has them.
  {
    const Glass &g = full;
    assert(style(choice_of("", "", "flat"), g) == FLAT && style(choice_of("", "", "window"), g) == WINDOW && style(choice_of("", "", "real"), g) == REAL);
  }
  assert(style(choice_of("", "", "real"), lite) == FLAT && style(choice_of("", "", "real"), ink) == LEVEL);

  // What is covered: Home Assistant counts how far open; an awning that is open is out.
  assert(covered(CURTAIN, 100) == 0 && covered(CURTAIN, 0) == 1 && covered(AWNING, 100) == 1 && covered(AWNING, 0) == 0);
  for (Kind k : {CURTAIN, AWNING, CASEMENT}) for (float p : {0.f, 25.f, 60.f, 100.f}) assert(std::fabs(position_of(k, covered(k, p)) - p) < 0.01f);

  // The edge and the finger: two halves of 100 pixels with 10 gathered at each side.
  const Track two{10, 100, 200};
  assert(two.edge(0) == 10 && two.edge(1) == 100 && two.covered(55, false) == 0.5f && two.covered(145, true) == 0.5f);
  const Track right{190, 0, 200};  // closes from the right
  assert(right.covered(190, false) == 0 && right.covered(0, false) == 1);
  assert(!right_half(two, 20, 20, 0.2f) && right_half(two, 180, 180, 0.2f));
  // Shut, the halves meet: the finger takes the one it pulls open.
  assert(!right_half(two, 104, 90, 1) && right_half(two, 96, 110, 1) && right_half(two, 180, 150, 1));

  // The arrows of open and close.
  assert(arrow(CURTAIN, SIDES, true) == Arrow::APART && arrow(CURTAIN, SIDES, false) == Arrow::TOGETHER);
  assert(arrow(CURTAIN, LEFT, true) == Arrow::LEFT && arrow(CURTAIN, RIGHT, true) == Arrow::RIGHT);
  assert(arrow(SHADE, DOWN, true) == Arrow::UP && arrow(SHADE, UP, true) == Arrow::DOWN);
  assert(arrow(CASEMENT, DOWN, true) == Arrow::UP && arrow(CASEMENT, SIDES, true) == Arrow::APART);
  assert(arrow(AWNING, DOWN, true) == Arrow::DOWN && arrow(AWNING, DOWN, false) == Arrow::UP);

  // The light outside: by the sun's times, else by the clock.
  assert(light(12 * 60, 8 * 60, 16 * 60) == DAY && light(16 * 60 + 10, 8 * 60, 16 * 60) == DUSK && light(17 * 60, 8 * 60, 16 * 60) == NIGHT);
  assert(light(12 * 60, -1, -1) == DAY && light(23 * 60, -1, -1) == NIGHT && light(7 * 60, -1, -1) == DUSK);
}
