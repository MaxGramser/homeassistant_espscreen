"""A panel with an ST7701S is reset by command (docs/SENSECAP_INDICATOR.md, "The panel's reset"): its setup starts with the
software reset, 0x01, or it comes up with other colours from one cold start to the next. Since ESPHome 2026.11 the
mipi_rgb driver sends that command only for a display that names no reset_pin."""
import re
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
# The models of mipi_rgb with an ST7701S that a board here uses: a new one joins the list.
ST7701S = {'ST7701S', 'SEEED-INDICATOR-D1', 'WAVESHARE-4-480X480'}
DISPLAY = re.compile(r'(?m)^  - platform: mipi_rgb\n((?:    .*\n|\s*#.*\n|\n)*)')


def displays():
    for path in sorted((ROOT / 'packages').rglob('*.yaml')):
        for block in DISPLAY.findall(path.read_text() + '\n'):
            model = re.search(r'(?m)^    model: (\S+)', block)
            if model:  # waveshare-ch422g.yaml leaves the model to its board files; none of them has an ST7701S
                yield path.relative_to(ROOT), model[1], block


class TheReset(unittest.TestCase):
    def test_no_display_with_an_st7701s_names_a_reset_pin(self):
        seen = set()
        for path, model, block in displays():
            if model not in ST7701S:
                continue
            seen.add(model)
            with self.subTest(file=str(path)):
                self.assertNotRegex(block, r'(?m)^    reset_pin:', 'the driver would leave out the software reset')
        self.assertEqual(seen, ST7701S, 'a model of the list that no board uses goes from the list')

    def test_the_indicators_reset_line_is_held_high_with_either_panel(self):
        board = (ROOT / 'packages/boards/seeed-sensecap-indicator-d1.yaml').read_text()
        line = re.search(r'id: panel_reset_released\n(?:      .*\n|    .*\n)*', board)[0].split('  - platform')[0]
        self.assertIn('restore_mode: ALWAYS_ON', line)
        self.assertRegex(line, r'pca9554: indicator_io\n\s+number: 5\n')
        for panel in ('GX', 'DX'):
            text = (ROOT / f'packages/hardware/sensecap-d1-panel/{panel}.yaml').read_text()
            self.assertNotRegex(text, r'(?m)^\s+number: 5$', 'the board file alone holds line 5')

    def test_esphomes_own_sequence_starts_with_the_reset(self):
        # Where ESPHome is installed, its own code says it: what the driver sends first without a reset pin.
        try:
            from esphome.components.mipi_rgb.display import MODELS
        except ImportError:
            self.skipTest('needs ESPHome')
        model = MODELS['SEEED-INDICATOR-D1']
        config = {'pixel_mode': '18bit', 'invert_colors': True, 'color_order': 'RGB', 'transform': 'disabled'}
        self.assertEqual(tuple(model.get_sequence(config, add_reset=True))[:2], (0x01, 0))


if __name__ == '__main__':
    unittest.main()
