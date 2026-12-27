#pragma once
// What the console and the widget column hold, from the size of the glass alone (docs/RESPONSIVE.md "The console and
// the widget column"). In millimetres, never in pixels or by a board's name: a ring is turned by a finger, and a finger
// is as wide on every board. Knows nothing of LVGL, of a page or of a tile; tests/test_spot_rule.cpp proves it, and
// prints what every board gets.
#include <algorithm>
#include <initializer_list>

namespace spot_rule {
// ---- The console
constexpr int SLOT_MM = 30;     // the least width of one instrument: rather one too few than one too small to turn
constexpr int CONSOLE_MM = 28;  // the least height of its rows: that ring and its words
constexpr int SLOTS = 4;        // more is a row of dials to read, not a few things at hand

// How many instruments stand side by side on a console `width_mm` wide (beside a widget column: what that leaves).
constexpr int slots(int width_mm) { return std::clamp(width_mm / SLOT_MM, 1, SLOTS); }
// How many of a page's rows the console takes, each `row_mm` high with `gap_mm` between them; 0 where it leaves the
// page no row of its own.
constexpr int rows(int page_rows, float row_mm, float gap_mm) {
  for (int n = 1; n < page_rows; ++n)
    if (n * row_mm + (n - 1) * gap_mm >= CONSOLE_MM) return n;
  return 0;
}

// ---- The widget column
constexpr int WIDE_MM = 145;   // a page this wide keeps a page of tiles beside the column: 7 inch lying down, and more
constexpr int COLUMN_MM = 52;  // the least width of the column: a clock in large digits, a name and a line

// How many of a page's columns the widget column takes, 0 for a glass too narrow for one.
constexpr int columns(int page_columns, int width_mm) {
  if (width_mm < WIDE_MM) return 0;
  for (int n = 1; n < page_columns; ++n)
    if (n * width_mm / page_columns >= COLUMN_MM) return n;
  return 0;
}
}  // namespace spot_rule
