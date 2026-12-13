#include "screen_text_en.h"
#define LIGHT_CONTROLS_TEST
#include "../components/smart_display/light_controls.h"
#include <cassert>
#include <utility>
// The colour card's values (components/smart_display/light_controls.h): what it reads from the light's tile. Home
// Assistant's attributes reach the tile through page_receiver.cpp; the card keeps nothing of its own.
int main() {
  using namespace light_controls;
  // Two standing controls fit the square glass, but never squeeze either track or its words.
  const auto standing = standing_white(440, 362, 12, 18, 68, 48, 136);
  assert(standing.fits());
  assert(standing.column == 214 && standing.track_width == 144 && standing.track_height == 274);
  assert(!standing_white(200, 362, 12, 18, 68, 48, 136).fits());
  assert(!standing_white(440, 140, 12, 18, 68, 48, 136).fits());
  assert(!standing_white(440, 362, 12, 18, 68, 48, 180).fits());
  assert(standing_white(440, 240, 12, 18, 68, 48, 136).fits());
  // Three columns need more room, but keep the same physical touch minimum and label guard.
  const auto rgb = standing_columns(440, 362, 12, 18, 68, 48, 96, 3);
  assert(rgb.fits() && rgb.column == 138 && rgb.track_width == 100 && rgb.track_height == 274);
  assert(3 * rgb.column + 2 * 12 <= 440);
  assert(!standing_columns(320, 362, 12, 18, 68, 48, 96, 3).fits());
  assert(!standing_columns(440, 140, 12, 18, 68, 48, 96, 3).fits());
  assert(!standing_columns(440, 362, 12, 18, 68, 48, 101, 3).fits());
  assert(!standing_columns(440, 362, 12, 18, 68, 48, 96, 0).fits());
  // The tighter standing insets give the controls more room on the Guition without losing touch length.
  const auto wide_rgb = standing_columns(440, 302, 12, 10, 54, 48, 96, 3);
  const auto wide_white = standing_white(440, 302, 12, 10, 54, 48, 136);
  assert(wide_rgb.fits() && wide_rgb.track_width == 116 && wide_rgb.track_height == 236);
  assert(wide_white.fits() && wide_white.track_width == 141 && wide_white.track_height == 236);
  const auto short_rgb = standing_columns(440, 162, 12, 10, 54, 48, 96, 3);
  assert(short_rgb.fits() && short_rgb.track_height == 96 && short_rgb.track_width == 57);
  assert(!standing_columns(440, 161, 12, 10, 54, 48, 96, 3).fits());
  assert(!standing_columns(440, 302, 12, 10, 54, 48, 117, 3).fits());
  // Compact horizontal fallback: 224x240 synthetic compact panel, both modes with the selector.
  const auto compact_rgb = compact_rows(200, 135, 5, 3, 40, 13, 54, 3);
  const auto compact_white = compact_rows(200, 135, 5, 3, 40, 13, 91, 2);
  assert(compact_rgb.fits() && compact_rgb.row_height == 41 && compact_rgb.track_width == 133 && compact_rgb.track_height == 39);
  assert(compact_white.fits() && compact_white.row_height == 65 && compact_white.track_width == 96 && compact_white.track_height == 40);
  assert(3 * compact_rgb.row_height + 2 * 5 <= 135);
  assert(compact_rgb.track_height + 2 * ((40 - compact_rgb.track_height + 1) / 2) >= 40);
  assert(!compact_rows(200, 129, 5, 3, 40, 13, 54, 3).fits());
  assert(!compact_rows(200, 135, 5, 3, 40, 13, 108, 2).fits());
  assert(!compact_rows(200, 135, 5, 3, 40, 20, 54, 3).fits());
  assert(!compact_rows(200, 135, 5, 3, 40, 13, 54, 4).fits());
  // Long translated headings and a reserved preset row are counted before selecting the fallback.
  assert(!compact_rows(200, 135 - 60, 5, 3, 40, 13, 54, 3).fits());
  // Reserve the same row for the selector fit check and for drawing four finger-sized presets.
  const int preset = standing_preset_pitch(14, 20, 8, 48, 12);
  assert(preset == 110);
  const int available = 302;
  for (int cols : {2, 3}) {
    const auto g = standing_columns(440, available - preset, 12, 10, 54, 48, 96, cols);
    assert(g.fits() && g.track_height >= 96);
    assert(g.height + 12 + (preset - 12) == available);
    assert(!standing_columns(440, 240 - preset, 12, 10, 54, 48, 96, cols).fits());
  }
  // A marker and its one-pixel outline stay inside the capsule even at both endpoints.
  for (const auto &g : {wide_rgb, wide_white, short_rgb}) {
    const int d = standing_marker_diameter(g.track_width), h = g.track_height;
    assert(d * 100 >= 55 * g.track_width && d * 100 <= 60 * g.track_width);
    for (const auto &range : {std::pair<int, int>{0, 100}, {0, 360}, {2200, 5000}}) {
      const int low = range.first, high = range.second;
      int previous = h;
      for (int v = low; v <= high; ++v) {
        const int y = standing_marker_top(h, d, 2, v, low, high);
        assert(y >= 2 && y + d <= h - 2 && y <= previous);
        const double r = (d + 2) / 2.0, cy = y + d / 2.0, cap = g.track_width / 2.0;
        assert(std::abs(cy - std::max(cap, std::min(h - cap, cy))) + r <= cap);
        const int point = (high - v) * (h - 1) / (high - low);
        assert(y == clamp(point - d / 2, 2, h - d - 2));
        previous = y;
      }
      assert(standing_marker_top(h, d, 2, high, low, high) == 2);
      assert(standing_marker_top(h, d, 2, low, low, high) == h - d - 2);
    }
    assert(standing_marker_top(h, d, 2, 0, 0, 100) == h - d - 2);
  }
  assert(standing_end(99, 100, 300) == 1);
  assert(standing_end(100, 100, 300) == 1);
  assert(standing_end(200, 100, 300) == 0);
  assert(standing_end(300, 100, 300) == -1);
  assert(standing_end(301, 100, 300) == -1);
  Values v;
  // A white shade waits for the light's own range, a sane one.
  assert(!v.temperature_ready());
  v.minimum = 2200; assert(!v.temperature_ready());
  v.maximum = 5000; assert(v.temperature_ready());
  v.maximum = 2000; assert(!v.temperature_ready());
  v.maximum = 30000; assert(!v.temperature_ready());
  v.maximum = 5000;
  assert(clamp(1800, v.minimum, v.maximum) == 2200);
  assert(clamp(6500, v.minimum, v.maximum) == 5000);
  assert(clamp(-1, 0, 360) == 0); assert(clamp(999, 0, 360) == 360);
  // The card is laid out again only when the light gains or loses a row; a new value is painted in place.
  Values a, b;
  a.color = true; b.color = true; b.hue = 120; b.brightness = 40;
  assert(a.same_rows(b));
  b.temperature = true;
  assert(!a.same_rows(b));
  b.brightness = 42; b.hue = 210; b.saturation = 0; b.kelvin = 3200;
  const auto white = view_values(b, true, ColourView::WHITE);
  const auto rgb_view = view_values(b, true, ColourView::RGB);
  assert(!white.color && white.temperature && white.kelvin == 3200 && white.brightness == 42);
  assert(rgb_view.color && !rgb_view.temperature && rgb_view.hue == 210 && rgb_view.saturation == 0 && rgb_view.brightness == 42);
  assert(b.color && b.temperature && view_values(b, false, ColourView::WHITE).same_rows(b));
  assert(view_values(a, true, ColourView::WHITE).same_rows(a));
}
