#pragma once
// A sensor's graph on a tile as an illustration (12-09): the trend of its averages, gentled, drawn as one smooth line
// over one even, light tone, into a picture of its own in the glass's 16 bits.
//
// What it knows: the averages, where each stands across the graph, the sizes and the three colours. It computes the
// curve for every column of pixels between pixels and mixes each pixel by how much of it the line and the area cover,
// four samples a column. LVGL's own line is drawn through whole-pixel points, with a rounded joint at every one: a
// gentle slope is a row of small beads however the points are chosen (tools/render/graph_study.py, 12-09).
// What it does not know: LVGL, the card, where the picture goes, or when it is drawn again (render_graph and
// extra_draw in the tile renderer; a board without PSRAM draws the gentled averages with LVGL's line instead).
// What proves it: tests/test_graph_picture.cpp.
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace graph_picture {

constexpr unsigned MOST = 24;  // the averages a graph draws (the add-on sends 24)

// The averages gentled for a trend to look at: each a Gaussian of its neighbours, `sigma` of them wide, the ends held
// to what lies inside. `in` and `out` may be the same.
inline void gentle(const float *in, float *out, unsigned n, float sigma) {
  if (n < 3 || sigma <= 0) {
    if (out != in) std::copy(in, in + n, out);
    return;
  }
  n = std::min(n, MOST);
  float copy[MOST];
  std::copy(in, in + n, copy);
  const int reach = static_cast<int>(std::ceil(3 * sigma));
  for (unsigned i = 0; i < n; ++i) {
    float sum = 0, weights = 0;
    for (int j = -reach; j <= reach; ++j) {
      const int k = std::clamp(static_cast<int>(i) + j, 0, static_cast<int>(n) - 1);
      const float weight = std::exp(-float(j * j) / (2 * sigma * sigma));
      sum += weight * copy[k];
      weights += weight;
    }
    out[i] = sum / weights;
  }
}

// How wide the gentling is on a tile, in averages (tools/render/graph_study.py, E).
constexpr float SIGMA = 1.0f;

// The averages of `history` placed in a graph `width` by `height`: each one present at its own 23rd of the width, all
// gentled (SIGMA), then scaled between the lowest and the highest with room for the line (`stroke`) at the top and the
// bottom. A missing average is left out and the line runs past it; a single one runs across the whole width. Writes up
// to MOST points into `xs` and `ys` and returns how many (render_graph, and the editor's cardPoints).
inline unsigned place(const float *history, unsigned count, int width, int height, int stroke, float *xs, float *ys,
                      float sigma = SIGMA) {
  float values[MOST];
  unsigned n = 0;
  for (unsigned i = 0; i < count && i < MOST; ++i) {
    if (!std::isfinite(history[i])) continue;
    xs[n] = stroke / 2.0f + i * ((width - stroke - 1) / float(MOST - 1));
    values[n++] = history[i];
  }
  if (!n) return 0;
  gentle(values, values, n, sigma);
  float lowest = values[0], highest = values[0];
  for (unsigned i = 1; i < n; ++i) {
    lowest = std::min(lowest, values[i]);
    highest = std::max(highest, values[i]);
  }
  const int top = stroke;
  for (unsigned i = 0; i < n; ++i) {
    const float level = highest > lowest ? (values[i] - lowest) / (highest - lowest) : 0.5f;
    ys[i] = height - stroke / 2.0f - 1 - level * (height - stroke - 1 - top);
  }
  if (n == 1) {
    xs[1] = float(width - 1);
    ys[1] = ys[0];
    n = 2;
  }
  return n;
}

// A monotone cubic through points with rising x (Fritsch-Carlson, as history_view::monotone), read at any x.
struct Curve {
  float x[MOST]{}, y[MOST]{}, m[MOST]{};
  unsigned n = 0;
  Curve(const float *xs, const float *ys, unsigned count) : n(std::min(count, MOST)) {
    if (n < 2) return;
    std::copy(xs, xs + n, x);
    std::copy(ys, ys + n, y);
    float d[MOST]{};
    for (unsigned i = 0; i + 1 < n; ++i) d[i] = x[i + 1] > x[i] ? (y[i + 1] - y[i]) / (x[i + 1] - x[i]) : 0.0f;
    m[0] = d[0];
    m[n - 1] = d[n - 2];
    for (unsigned i = 1; i + 1 < n; ++i) m[i] = d[i - 1] * d[i] <= 0 ? 0.0f : (d[i - 1] + d[i]) / 2;
    for (unsigned i = 0; i + 1 < n; ++i) {
      if (d[i] == 0) {
        m[i] = m[i + 1] = 0;
        continue;
      }
      const float a = m[i] / d[i], b = m[i + 1] / d[i], sum = a * a + b * b;
      if (sum > 9) {
        const float scale = 3 / std::sqrt(sum);
        m[i] = scale * a * d[i];
        m[i + 1] = scale * b * d[i];
      }
    }
  }
  // The height at `at` (between the first and the last x) and how steeply it rises there.
  void at(float at, float &value, float &slope) const {
    unsigned i = 0;
    while (i + 2 < n && at >= x[i + 1]) ++i;
    const float h = std::max(x[i + 1] - x[i], 1e-3f), t = std::clamp((at - x[i]) / h, 0.0f, 1.0f), t2 = t * t,
                t3 = t2 * t;
    value = (2 * t3 - 3 * t2 + 1) * y[i] + (t3 - 2 * t2 + t) * h * m[i] + (-2 * t3 + 3 * t2) * y[i + 1] +
            (t3 - t2) * h * m[i + 1];
    slope = ((6 * t2 - 6 * t) * y[i] + (3 * t2 - 4 * t + 1) * h * m[i] + (-6 * t2 + 6 * t) * y[i + 1] +
             (3 * t2 - 2 * t) * h * m[i + 1]) /
            h;
  }
};

// A colour of 0xRRGGBB as the glass takes it, 5-6-5 bits.
inline uint16_t rgb565(uint32_t c) {
  return static_cast<uint16_t>(((c >> 8) & 0xF800) | ((c >> 5) & 0x07E0) | ((c >> 3) & 0x001F));
}

// `top` over `under` at `share` (0 to 1), per channel.
inline uint32_t over(uint32_t top, uint32_t under, float share) {
  share = std::clamp(share, 0.0f, 1.0f);
  uint32_t out = 0;
  for (int s = 0; s < 24; s += 8) {
    const float a = float((top >> s) & 0xFF), b = float((under >> s) & 0xFF);
    out |= static_cast<uint32_t>(std::lround(b + (a - b) * share)) << s;
  }
  return out;
}

inline float overlap(float a0, float a1, float b0, float b1) {
  return std::max(0.0f, std::min(a1, b1) - std::max(a0, b0));
}

// The picture, `width` by `height` pixels of 16 bits, row by row: the ground, the area under the curve in `area` down
// to the bottom, and the line of `stroke` pixels in `line` on top, its ends round. `xs` and `ys` are the points in the
// picture's own pixels (rising x). The rows above the curve's line are filled with the ground only once.
inline void draw(uint16_t *px, int width, int height, const float *xs, const float *ys, unsigned n, float stroke,
                 uint32_t line, uint32_t area, uint32_t ground) {
  if (!px || width < 1 || height < 1) return;
  const uint16_t plain = rgb565(ground);
  std::fill(px, px + static_cast<size_t>(width) * height, plain);
  if (n < 2) return;
  const Curve curve(xs, ys, n);
  constexpr int SUB = 4;
  constexpr int ROWS = 256;  // on the stack, 2 KB: a tile's graph is far lower; a taller one keeps the ground below
  float lit[ROWS], under[ROWS];
  const int rows = std::min(height, ROWS);
  const float first = curve.x[0], last = curve.x[curve.n - 1], r = stroke / 2;
  for (int col = 0; col < width; ++col) {
    int top = rows;
    std::fill(lit, lit + rows, 0.0f);
    std::fill(under, under + rows, 0.0f);
    for (int k = 0; k < SUB; ++k) {
      const float sx = col + (k + 0.5f) / SUB, cx = std::clamp(sx, first, last), dx = sx - cx;
      float y, slope;
      curve.at(cx, y, slope);
      // Along the curve the line keeps its width across its slope; past either end it is half a disc.
      const float half =
          dx == 0 ? r * std::sqrt(1 + slope * slope) : (std::fabs(dx) < r ? std::sqrt(r * r - dx * dx) : -1.0f);
      if (half < 0) continue;
      const int from = std::max(0, static_cast<int>(std::floor(y - half)));
      top = std::min(top, from);
      for (int row = from; row < rows; ++row) {
        lit[row] += overlap(row, row + 1, y - half, y + half) / SUB;
        if (dx == 0) under[row] += overlap(row, row + 1, y, float(height)) / SUB;
        else if (row > y + half) break;
      }
    }
    for (int row = top; row < rows; ++row) {
      if (lit[row] <= 0 && under[row] <= 0) continue;
      px[static_cast<size_t>(row) * width + col] = rgb565(over(line, over(area, ground, under[row]), lit[row]));
    }
  }
}

}  // namespace graph_picture
