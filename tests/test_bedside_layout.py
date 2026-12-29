"""The bedside clock selects a digit step that fits its actual card, including a round screen's inset room."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class BedsideLayout(unittest.TestCase):
    def test_a_smaller_room_uses_a_fitting_existing_digit_step(self):
        compiler = shutil.which(os.environ.get('CXX', 'clang++')) or shutil.which('g++')
        if not compiler:
            self.skipTest('no C++ compiler')
        source = (ROOT / 'components/smart_display/bedside_clock_lvgl.h').read_text()
        layout = source[source.index('struct BedsideLayout {'):source.index('// The names of a bedside')]
        harness = r'''
#include <algorithm>
#include <array>
#include <cassert>
#include <string>
#include <vector>
#include "ui_scale.h"
struct lv_font_t { int height, digit_h, width; };
constexpr unsigned BEDSIDE_KEYS = 3;
const lv_font_t own{177, 110, 377}, display{140, 87, 300}, setpoint{87, 54, 184}, clock_face{53, 33, 113}, small{23, 14, 50};
const lv_font_t *small_font = &small;
const lv_font_t *bedside_digits() { return &own; }
std::array<const lv_font_t *, 3> digit_steps() { return {&display, &setpoint, &clock_face}; }
int lv_font_get_line_height(const lv_font_t *font) { return font->height; }
int text_width(const std::string &text, const lv_font_t *font) { return font->width * (text == "00" ? 2 : 5) / 5; }
void digit_box(const lv_font_t *font, int &top, int &height) { top = 0; height = font->digit_h; }
'''
        checks = r'''
int main() {
  ui::configure(266, "compact", 466, 466, "round");
  const auto inset = bedside_layout(334, 212, 3, {});
  assert(inset.fits && inset.font != &own);
  assert(text_width("00:00", inset.font) <= inset.digits_w);
  const auto roomy = bedside_layout(600, 400, 16, {});
  assert(roomy.fits && roomy.font == &own);
  unsigned fitted = 0;
  for (int w = 100; w <= 650; w += 17) for (int h = 100; h <= 650; h += 19)
    for (unsigned count = 0; count <= BEDSIDE_KEYS; ++count) {
      const auto l = bedside_layout(w, h, 3, std::vector<std::string>(count, "Lamp"));
      if (!l.fits) continue;
      ++fitted;
      assert(text_width(l.mode == BedsideLayout::STACK ? "00" : "00:00", l.font) <= l.digits_w);
      assert(l.digits_y >= -3);
      assert(l.digits_y + (l.mode == BedsideLayout::STACK ? 2 * l.digit_h + l.line_gap : l.digit_h) <= h + 3);
      for (unsigned i = 0; i < l.keys; ++i) {
        assert(l.key_x[i] >= 0 && l.key_x[i] + l.key <= w);
        assert(l.key_y[i] >= 0 && l.key_y[i] + l.key <= h + 3);
      }
    }
  assert(fitted > 1000);
}
'''
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / 'bedside.cpp'
            path.write_text(harness + layout + checks)
            subprocess.run([compiler, '-std=c++17', '-Wall', '-Wextra', '-Werror',
                            '-I', str(ROOT / 'components/smart_display'), str(path), '-o', str(path.with_suffix(''))],
                           check=True, text=True)
            subprocess.run([str(path.with_suffix(''))], check=True, text=True)
