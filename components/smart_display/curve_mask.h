#pragma once
// A line through a row of values as a mask: how much of each pixel the line, the breath of colour under it and the dot
// at this moment cover, one byte a pixel (plugin API 0.39, ui::graph). The colour comes when the mask is drawn, so one
// mask serves both looks and every card's colour, and a gradient or a photo under it shows through.
//
// What it knows: the points in the mask's own pixels, the sizes, and where "now" is. It computes the curve for every
// column between pixels, four samples a column, as graph_picture.h does for a sensor's graph; that one mixes two
// colours with the card's into 16 bits, for a card that is even. LVGL's own line is drawn through whole pixels with a
// joint at each: a gentle slope is a row of beads.
// What it does not know: LVGL, colours, or what the values mean.
// What proves it: tests/test_curve_mask.cpp.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace curve_mask {

struct Point {
  float x, y;
};

// A value at its place in the row (which need not be a whole one: an average stands in the middle of what it is of).
struct Spot {
  float index, value;
};

// The values a line `width` pixels wide shows. A day of measurements in a cell is a scribble, so there each point is
// the average of the ones it stands for, at the average of their places: at any other place a smooth row gets bends. A
// row that turns only a few times is no scribble, and keeps enough points to stay round. The first and the last value
// stay what they are, and a value that is not there (NAN) is left out.
template <class Values>
inline std::vector<Spot> thinned(const Values &values, int width, int stroke) {
  std::vector<Spot> spots;
  const size_t many = values.size(), calm = std::max(8, width / std::max(1, stroke * 4));
  size_t fit = std::min(many, calm), turns = 0;
  if (many > fit) {
    float before = NAN, way = 0;
    for (const float v : values) {
      if (!std::isfinite(v)) continue;
      const float d = std::isfinite(before) ? v - before : 0;
      if (d * way < 0) ++turns;
      if (d != 0) way = d;
      before = v;
    }
    if (turns * 4 <= calm) fit = std::min<size_t>(many, std::max<int>(calm, width / std::max(2, stroke)));
  }
  for (size_t k = 0; many && k < fit; ++k) {
    const float step = fit > 1 ? float(many - 1) / (fit - 1) : 0, index = k * step;
    const bool end = k == 0 || k + 1 == fit;
    const int from = end ? int(std::lround(index)) : int(std::ceil(index - step / 2)),
              to = end ? from : int(std::floor(index + step / 2));
    float sum = 0, places = 0;
    int count = 0;
    for (int i = std::max(0, from); i <= to && i < int(many); ++i)
      if (std::isfinite(values[i])) sum += values[i], places += i, ++count;
    if (count) spots.push_back({places / count, sum / count});
  }
  return spots;
}

// How steep the curve is in each point: a monotone cubic (Fritsch-Carlson), so the line never swings past a value.
template <class Points, class Slopes>
inline void slopes(const Points &p, Slopes &m) {
  const size_t n = p.size();
  m.assign(n, 0.0f);
  if (n < 2) return;
  auto step = [&](size_t i) { return p[i + 1].x > p[i].x ? (p[i + 1].y - p[i].y) / (p[i + 1].x - p[i].x) : 0.0f; };
  m[0] = step(0);
  m[n - 1] = step(n - 2);
  for (size_t i = 1; i + 1 < n; ++i) {
    const float a = step(i - 1), b = step(i);
    m[i] = a * b <= 0 ? 0.0f : (a + b) / 2;
  }
  for (size_t i = 0; i + 1 < n; ++i) {
    const float d = step(i);
    if (d == 0) {
      m[i] = m[i + 1] = 0;
      continue;
    }
    const float a = m[i] / d, b = m[i + 1] / d, sum = a * a + b * b;
    if (sum > 9) {
      const float scale = 3 / std::sqrt(sum);
      m[i] = scale * a * d;
      m[i + 1] = scale * b * d;
    }
  }
}

// The curve's height and its slope at `x`, from the stretch `i` (kept by the caller: x only grows).
template <class Points, class Slopes>
inline void at(const Points &p, const Slopes &m, size_t &i, float x, float &y, float &slope) {
  while (i + 2 < p.size() && x >= p[i + 1].x) ++i;
  const float h = std::max(p[i + 1].x - p[i].x, 1e-3f), t = std::clamp((x - p[i].x) / h, 0.0f, 1.0f), t2 = t * t,
              t3 = t2 * t;
  y = (2 * t3 - 3 * t2 + 1) * p[i].y + (t3 - 2 * t2 + t) * h * m[i] + (-2 * t3 + 3 * t2) * p[i + 1].y +
      (t3 - t2) * h * m[i + 1];
  slope = ((6 * t2 - 6 * t) * p[i].y + (3 * t2 - 4 * t + 1) * h * m[i] + (-6 * t2 + 6 * t) * p[i + 1].y +
           (3 * t2 - 2 * t) * h * m[i + 1]) /
          h;
}

struct Shape {
  float stroke = 3;
  float area = 0.30f;   // how strong the colour under the line is where it touches the line; it is gone at the bottom
  float floor = 0;      // the height the area runs down to (0: the mask's own)
  float now_x = -1;     // past this x the line is what is still to come: fainter, without colour under it. -1: none
  float dot = 0;        // the radius of the dot on the line at now_x (or at its end), 0 for none
  float gap = 0;        // the clear ring around the dot
  float later = 0.38f;  // how strong the line is past now_x
};

// 4 by 4 ordered noise, -0.5 to 0.5: a soft colour fades in steps of 16 bits, which shows as bands without it.
inline float noise(int x, int y) {
  static constexpr uint8_t BAYER[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
  return (BAYER[(y & 3) * 4 + (x & 3)] + 0.5f) / 16 - 0.5f;
}

// Fills `a` (width by height bytes) with the line through `p` (x rising, in the mask's pixels).
template <class Points>
inline void draw(uint8_t *a, int width, int height, const Points &p, const Shape &s) {
  if (!a || width < 1 || height < 1) return;
  std::fill(a, a + static_cast<size_t>(width) * height, 0);
  if (p.size() < 2) return;
  std::vector<float> m;
  slopes(p, m);
  constexpr int SUB = 4;
  // Of each row in a column: how much the line covers, how much the colour does in the row the line runs through, and
  // in how many of the samples the colour starts whole at this row (added up on the way down, so a high graph costs no
  // more per sample than a low one).
  std::vector<float> lit(height), under(height);
  std::vector<uint8_t> starts(height + 1);
  const float first = p.front().x, last = p.back().x, r = s.stroke / 2;
  const float bottom = s.floor > 0 ? s.floor : float(height);
  float crown = p.front().y;
  for (const auto &q : p) crown = std::min(crown, q.y);
  size_t stretch = 0;
  float dot_x = s.now_x >= 0 ? std::clamp(s.now_x, first, last) : last, dot_y = 0, ignored = 0;
  {
    size_t from = 0;
    at(p, m, from, dot_x, dot_y, ignored);
  }
  for (int col = 0; col < width; ++col) {
    int top = height;
    std::fill(lit.begin(), lit.end(), 0.0f);
    std::fill(under.begin(), under.end(), 0.0f);
    std::fill(starts.begin(), starts.end(), 0);
    for (int k = 0; k < SUB; ++k) {
      const float sx = col + (k + 0.5f) / SUB, cx = std::clamp(sx, first, last), dx = sx - cx;
      float y, slope;
      at(p, m, stretch, cx, y, slope);
      // Along the curve the line keeps its width across its slope; past either end it is half a disc.
      const float half =
          dx == 0 ? r * std::sqrt(1 + slope * slope) : (std::fabs(dx) < r ? std::sqrt(r * r - dx * dx) : -1.0f);
      if (half < 0) continue;
      const bool later = s.now_x >= 0 && sx > s.now_x;
      const int from = std::max(0, static_cast<int>(std::floor(y - half)));
      top = std::min(top, from);
      for (int row = from; row < height && row <= y + half; ++row) {
        const float in = std::max(0.0f, std::min(row + 1.0f, y + half) - std::max(float(row), y - half));
        lit[row] += in * (later ? s.later : 1.0f) / SUB;
      }
      if (dx == 0 && !later && s.area > 0) {
        const int row = std::clamp(static_cast<int>(std::floor(y)), 0, height - 1);
        under[row] += std::clamp(row + 1.0f - y, 0.0f, 1.0f) / SUB;
        ++starts[row + 1];
      }
    }
    int whole = 0;
    for (int row = top; row < height; ++row) {
      whole += starts[row];
      under[row] += float(whole) / SUB;
      if (lit[row] <= 0 && under[row] <= 0) continue;
      // The colour is strongest under the line's highest point and gone at the bottom, on one scale for the whole
      // graph, so it reads as light falling from the line and not as a filled shape.
      const float fall = std::clamp((bottom - row) / std::max(1.0f, bottom - crown), 0.0f, 1.0f);
      float soft = under[row] * s.area * fall;
      if (soft > 0) soft = std::clamp(soft + noise(col, row) * 0.034f, 0.0f, 1.0f);
      const float line = std::clamp(lit[row], 0.0f, 1.0f);
      a[static_cast<size_t>(row) * width + col] = static_cast<uint8_t>(std::lround(255 * (line + (1 - line) * soft)));
    }
  }
  if (s.dot <= 0) return;
  const float out = s.dot + s.gap;
  for (int row = std::max(0, int(dot_y - out - 1)); row <= std::min(height - 1, int(dot_y + out + 1)); ++row)
    for (int col = std::max(0, int(dot_x - out - 1)); col <= std::min(width - 1, int(dot_x + out + 1)); ++col) {
      const float d = std::hypot(col + 0.5f - dot_x, row + 0.5f - dot_y);
      const float clear = std::clamp(out + 0.5f - d, 0.0f, 1.0f), full = std::clamp(s.dot + 0.5f - d, 0.0f, 1.0f);
      uint8_t &px = a[static_cast<size_t>(row) * width + col];
      px = static_cast<uint8_t>(std::lround(255 * full + (1 - full) * (1 - clear) * px));
    }
}

}  // namespace curve_mask
