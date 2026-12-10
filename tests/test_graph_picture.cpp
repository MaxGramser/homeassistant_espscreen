// clang++ -std=c++17 -Wall -Wextra -Werror -I. tests/test_graph_picture.cpp -o /tmp/test_graph_picture && /tmp/test_graph_picture
// A tile's graph as an illustration (components/smart_display/graph_picture.h): the gentled averages, the curve read
// between them, the glass's colours, and the picture's ground, area and line.
#include "../components/smart_display/graph_picture.h"
#include <cassert>
#include <cmath>
#include <vector>

using namespace graph_picture;

static bool near(float a, float b, float within = 1e-3f) { return std::fabs(a - b) <= within; }

int main() {
  // ---- gentle: an even run stays even, a spike spreads and keeps its sum's place, ends are held
  {
    float even[24];
    for (float &v : even) v = 3.5f;
    gentle(even, even, 24, 1.0f);
    for (float v : even) assert(near(v, 3.5f));
    float spike[24] = {};
    spike[12] = 10;
    float out[24];
    gentle(spike, out, 24, 1.0f);
    assert(out[12] < 10 && out[12] > out[11] && near(out[11], out[13]) && out[11] > out[10]);
    assert(out[0] == 0 && out[23] >= 0);
    // Too few to gentle, or no width: left as they are.
    float two[2] = {1, 9}, kept[2];
    gentle(two, kept, 2, 1.0f);
    assert(kept[0] == 1 && kept[1] == 9);
    gentle(spike, out, 24, 0);
    assert(out[12] == 10);
  }
  // ---- the curve goes through its points and never beyond them between two (monotone)
  {
    const float xs[] = {0, 10, 20, 30}, ys[] = {40, 10, 10, 30};
    const Curve c(xs, ys, 4);
    float y, slope;
    for (int i = 0; i < 4; ++i) { c.at(xs[i], y, slope); assert(near(y, ys[i], 1e-2f)); }
    for (float x = 10; x <= 20; x += 0.25f) { c.at(x, y, slope); assert(near(y, 10, 1e-3f) && near(slope, 0, 1e-3f)); }
    for (float x = 0; x <= 10; x += 0.25f) { c.at(x, y, slope); assert(y <= 40.001f && y >= 9.999f && slope <= 1e-3f); }
  }
  // ---- colours: 5-6-5 bits, and one over another by a share
  assert(rgb565(0xFFFFFF) == 0xFFFF && rgb565(0x000000) == 0 && rgb565(0xFF0000) == 0xF800 && rgb565(0x00FF00) == 0x07E0);
  assert(rgb565(0x0000FF) == 0x001F);
  assert(over(0xFFFFFF, 0x000000, 0) == 0 && over(0xFFFFFF, 0x000000, 1) == 0xFFFFFF && over(0xFF0000, 0x0000FF, 0.5f) == 0x800080);
  // ---- the picture: a level line across the middle, the area below it, the ground above, round ends
  {
    const int w = 40, h = 20;
    std::vector<uint16_t> px(w * h, 0x1234);
    const float xs[] = {5, 35}, ys[] = {10, 10};
    const uint32_t line = 0x2196F3, area = 0x203040, ground = 0x1A1A1A;
    draw(px.data(), w, h, xs, ys, 2, 2, line, area, ground);
    auto at = [&](int x, int y) { return px[y * w + x]; };
    // The line's two rows, whole (9 and 10 hold y 9..11 when the line is 2 wide around y=10).
    assert(at(20, 9) == rgb565(line) && at(20, 10) == rgb565(line));
    // Above it the ground, below it the area to the bottom.
    assert(at(20, 2) == rgb565(ground) && at(20, 12) == rgb565(area) && at(20, 19) == rgb565(area));
    // Outside its first and last point: no area, and past the round end only ground.
    assert(at(2, 15) == rgb565(ground) && at(38, 15) == rgb565(ground) && at(0, 10) == rgb565(ground));
    // The end itself is a half disc, so the column right of the end is partly lit.
    assert(at(35, 10) != rgb565(ground) && at(35, 10) != rgb565(line));
    // Nothing of the earlier picture is left.
    for (uint16_t v : px) assert(v != 0x1234);
  }
  // ---- a line between pixels mixes into both rows it touches (no staircase, no bead)
  {
    const int w = 30, h = 20;
    std::vector<uint16_t> px(w * h);
    const float xs[] = {0, 29}, ys[] = {5.5f, 5.5f};
    draw(px.data(), w, h, xs, ys, 2, 2, 0xFFFFFF, 0x000000, 0x000000);
    // y 4.5..6.5: row 4 and row 6 half lit, row 5 whole.
    assert(px[5 * w + 15] == 0xFFFF);
    assert(px[4 * w + 15] == px[6 * w + 15] && px[4 * w + 15] != 0 && px[4 * w + 15] != 0xFFFF);
  }
  // ---- nothing to draw: the ground only; no picture: nothing happens
  {
    std::vector<uint16_t> px(4 * 4, 7);
    const float xs[] = {1}, ys[] = {1};
    draw(px.data(), 4, 4, xs, ys, 1, 2, 0xFFFFFF, 0x888888, 0x000000);
    for (uint16_t v : px) assert(v == 0);
    draw(nullptr, 4, 4, xs, ys, 1, 2, 0, 0, 0);
  }
  return 0;
}
