#pragma once
// The drawing Paper brings: a slider as a pen draws one (docs/THEMES.md, "A drawing of your own"). A line that wavers a
// little, hatched up to where it stands, and a dot of ink there. It gets a Level (theme_drawings.h) and knows nothing else.
namespace theme_own {
using namespace theme_draw;

inline void slider(lv_layer_t *layer, const Level &l) {
  const int room = along(l), side = across(l), pen = std::max(1, ui::px(2)), knob = std::min(side, ui::px(20));
  const auto at = [&](float a, float b) {  // a place along the slider from its low end, and across it
    const float x = l.reversed != l.upright ? room - a : a;
    return l.upright ? lv_point_precise_t{static_cast<lv_value_precise_t>(l.at.x1 + b), static_cast<lv_value_precise_t>(l.at.y1 + x)}
                     : lv_point_precise_t{static_cast<lv_value_precise_t>(l.at.x1 + x), static_cast<lv_value_precise_t>(l.at.y1 + b)};
  };
  const auto stroke = [&](float a1, float b1, float a2, float b2, int width, uint32_t color) {
    const auto p = at(a1, b1), q = at(a2, b2);
    line(layer, p.x, p.y, q.x, q.y, width, color, true);
  };
  const float middle = side / 2.0f, end = knob / 2.0f + l.reach * (room - knob);
  // Up to where it stands: hatching, as wide as a finger's track and never higher than the slider.
  if (l.shown && side >= ui::px(10)) {
    const int step = std::max(4, ui::px(7));
    const float high = side * 0.36f;
    for (float a = pen; a + high * 0.6f < end - knob * 0.6f; a += step) stroke(a, middle + high, a + high * 0.6f, middle - high, pen, l.lit);
  }
  // The line under it, drawn in one go and not quite straight.
  const int bend = std::max(8, ui::px(26));
  float before = middle;
  for (int a = 0, n = 0; a < room; a += bend, ++n) {
    const int next = std::min(room - 1, a + bend);
    const float to = middle + std::sin(n * 1.9f) * std::min(1.5f, side / 12.0f);
    stroke(a, before, next, to, pen, a < end && l.shown ? l.lit : l.quiet);
    before = to;
  }
  if (!l.shown) return;
  const auto dot_at = at(end, middle);
  dot(layer, static_cast<int>(dot_at.x), static_cast<int>(dot_at.y), knob, l.mark);
}

}  // namespace theme_own
