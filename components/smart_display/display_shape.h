#pragma once
// The usable rectangles of circular glass. Pure geometry, independent of
// LVGL, board names and entity state. Native frames consume these bounds;
// controls, drawing and navigation stay with their existing owners.
//
// Adapted from the round-display work of kegelmeier in
// MaxGramser/homeassistant_espscreen pull request 435 (LILYGO H0175Y003AM,
// the same 466 x 466 CO5300 panel). tests/test_display_shape.cpp checks
// whole rectangles, including the footer's touch band.
#include <algorithm>
#include <cmath>

#ifndef SCREEN_ROUND
#define SCREEN_ROUND 0
#endif

namespace display_shape {
struct Rect {
  int x = 0, y = 0, w = 0, h = 0;
};

inline int radius(int width, int height, int edge) {
  return std::max(0, std::min(width, height) / 2 - std::max(0, edge));
}

inline Rect band(int width, int height, int edge, int top, int bottom) {
  const int r = radius(width, height, edge), cy = height / 2;
  const int dy = std::max(std::abs(top - cy), std::abs(bottom - cy));
  const int half = dy < r ? static_cast<int>(std::floor(std::sqrt(double(r) * r - double(dy) * dy))) : 0;
  return {width / 2 - half, top, 2 * half, std::max(0, bottom - top)};
}

inline Rect workspace(int width, int height, int edge) {
  const int half = static_cast<int>(std::floor(radius(width, height, edge) / std::sqrt(2.0)));
  return {width / 2 - half, height / 2 - half, 2 * half, 2 * half};
}

inline Rect footer(int width, int height, int edge, int touch) {
  const int r = radius(width, height, edge);
  // Three finger-sized zones and an edge-sized gap leave the centered
  // controls their native height.
  const int half = std::min(r, touch * 3 / 2 + edge / 2);
  const int bottom =
      height / 2 + static_cast<int>(std::floor(std::sqrt(std::max(0.0, double(r) * r - double(half) * half))));
  return band(width, height, edge, std::max(height / 2, bottom - touch), bottom);
}

struct Home {
  Rect status, heading, grid, footer;
};

inline Home home(int width, int height, int edge, int touch, int line, int mark, int gap, int row_gap) {
  Home f;
  const int top = height / 2 - radius(width, height, edge) + touch * 2 / 5;
  f.status = band(width, height, edge, top, top + line);
  const int title_y = top + line + row_gap;
  f.heading = band(width, height, edge, title_y, title_y + std::max(line, mark));
  f.footer = footer(width, height, edge, touch);
  f.grid = band(width, height, edge, f.heading.y + f.heading.h + gap, f.footer.y - gap);
  // Center the controls on the physical glass, keeping both the heading
  // and the footer clear. Use the full safe chord at the grid's final
  // vertical position.
  const int middle = height / 2;
  const int half = std::max(0, std::min(middle - f.grid.y, f.grid.y + f.grid.h - middle));
  f.grid = band(width, height, edge, middle - half, middle + half);
  // Share the space above the fixed grid evenly between the two header
  // rows.
  const int heading_y = f.status.y + f.status.h + (f.grid.y - f.status.y - f.status.h - f.heading.h) / 2;
  f.heading = band(width, height, edge, heading_y, heading_y + f.heading.h);
  return f;
}
}  // namespace display_shape
