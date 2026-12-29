// clang++ -std=c++17 -Wall -Wextra -Werror -I. tests/test_curve_mask.cpp -o /tmp/test_curve_mask && /tmp/test_curve_mask
// A plugin's graph as a mask (components/smart_display/curve_mask.h): the line, the colour under it, the dot at this
// moment with the clear ring around it, and what is still to come.
#include "../components/smart_display/curve_mask.h"
#include <cassert>
#include <cmath>
#include <vector>

using namespace curve_mask;

int main() {
  constexpr int W = 120, H = 60;
  std::vector<uint8_t> a(W * H);
  auto at = [&](int x, int y) { return int(a[size_t(y) * W + x]); };

  // ---- a flat line: whole on its middle row, soft at no edge it has not, colour under it and none over it
  {
    const std::vector<Point> p = {{4, 20}, {60, 20}, {116, 20}};
    Shape s;
    s.stroke = 4;
    draw(a.data(), W, H, p, s);
    assert(at(60, 20) == 255 && at(60, 19) == 255 && at(60, 16) == 0 && at(60, 10) == 0);
    assert(at(60, 24) > 50 && at(60, 24) < 100);       // the breath of colour, where it is strongest
    assert(at(60, 24) > at(60, 40) && at(60, 58) < 12);  // and gone at the foot
    assert(at(1, 40) == 0 && at(118, 40) == 0);        // none beside the line
    // The ends are round: past the last point half a disc, and nothing beyond it.
    assert(at(117, 20) > 200 && at(119, 20) == 0);
  }
  // ---- no colour under it when the caller wants none
  {
    const std::vector<Point> p = {{4, 20}, {116, 20}};
    Shape s;
    s.area = 0;
    draw(a.data(), W, H, p, s);
    assert(at(60, 20) == 255 && at(60, 30) == 0);
  }
  // ---- the line never swings past its values: between two equal points it stays level, after a step too
  {
    const std::vector<Point> p = {{0, 50}, {40, 50}, {80, 10}, {120, 10}};
    std::vector<float> m;
    slopes(p, m);
    size_t i = 0;
    float y, slope;
    for (float x = 0; x <= 120; x += 0.5f) {
      curve_mask::at(p, m, i, x, y, slope);
      assert(y >= 9.99f && y <= 50.01f && slope <= 1e-3f);
    }
  }
  // ---- this moment: the dot on the line, a clear ring around it, and after it a fainter line without colour
  {
    const std::vector<Point> p = {{4, 30}, {116, 30}};
    Shape s;
    s.stroke = 4;
    s.now_x = 60;
    s.dot = 6;
    s.gap = 3;
    draw(a.data(), W, H, p, s);
    assert(at(60, 30) == 255 && at(60, 26) == 255);
    assert(at(67, 30) == 0 && at(52, 30) == 0 && at(60, 37) == 0);  // the ring takes the line and the colour away
    assert(at(30, 30) == 255 && at(90, 30) > 60 && at(90, 30) < 130);
    assert(at(30, 40) > 0 && at(90, 40) == 0);
  }
  // ---- a long row thinned to a narrow line: a smooth arc keeps bending one way (no knots), and its top stays round
  for (int many : {25, 41, 60, 121})
    for (int width : {44, 90, 220}) {
      std::vector<float> arc(many);
      for (int i = 0; i < many; ++i) arc[i] = std::sin(3.14159265f * i / (many - 1));
      const auto spots = thinned(arc, width, 3);
      assert(spots.size() >= 14 && spots.front().index == 0 && spots.back().index == many - 1);
      float before = INFINITY;
      for (size_t i = 1; i < spots.size(); ++i) {
        const float steep = (spots[i].value - spots[i - 1].value) / (spots[i].index - spots[i - 1].index);
        assert(spots[i].index > spots[i - 1].index && steep < before + 1e-4f);
        before = steep;
      }
    }
  // ---- a straight row stays straight; a scribble is averaged to what the width can show; what is not there is left out
  {
    std::vector<float> ramp(97), noisy(288);
    for (int i = 0; i < 97; ++i) ramp[i] = 2.0f * i;
    for (const auto &spot : thinned(ramp, 90, 3)) assert(std::fabs(spot.value - 2 * spot.index) < 1e-3f);
    for (int i = 0; i < 288; ++i) noisy[i] = float(i * 7919 % 13);
    assert(thinned(noisy, 120, 3).size() == 10 && thinned(std::vector<float>{}, 120, 3).empty());
    ramp[0] = NAN;
    for (const auto &spot : thinned(ramp, 90, 3)) assert(std::isfinite(spot.value) && spot.index > 0);
  }
  // ---- nothing to draw, and points outside the mask, leave it whole
  {
    draw(a.data(), W, H, std::vector<Point>{{4, 4}}, Shape{});
    for (uint8_t v : a) assert(v == 0);
    draw(a.data(), W, H, std::vector<Point>{{-20, -30}, {200, 90}}, Shape{});
    draw(a.data(), 0, H, std::vector<Point>{{0, 0}, {1, 1}}, Shape{});
  }
}
