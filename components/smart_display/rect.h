#pragma once
// A rectangle on the glass: the one shape a layout is worked out in. The plain headers that decide where the parts of a
// card stand (media_card.h, climate_card.h, tall_tile.h, ...) give these, and what draws a part (kit.h) takes one.
// Free of LVGL. The tests of those layouts prove it with them.
namespace ui {
struct Rect {
  int x = 0, y = 0, w = 0, h = 0;
  constexpr int right() const { return x + w; }
  constexpr int bottom() const { return y + h; }
  constexpr int cx() const { return x + w / 2; }
  constexpr int cy() const { return y + h / 2; }
  constexpr bool empty() const { return w <= 0 || h <= 0; }
  constexpr bool operator==(const Rect &o) const { return x == o.x && y == o.y && w == o.w && h == o.h; }
};
}  // namespace ui
