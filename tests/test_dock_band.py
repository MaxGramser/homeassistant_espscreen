"""The room of a Dock that always stands (docs/MODULES.md): boards.json gives the editor and the MCP server the number of
pixels the firmware takes, dock_layout.h band(), on every board that offers it."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / 'tools'), str(ROOT / 'screen_manager/app')]
import font_metrics  # noqa: E402
import profiles  # noqa: E402

SHAPES = json.loads((ROOT / 'screen_manager/app/boards.json').read_text())


class DockBand(unittest.TestCase):
    def test_only_a_lit_glass_larger_than_four_inches_with_the_dock_has_one(self):
        for board in profiles.BOARDS:
            shape = SHAPES[board]
            large = int((shape['width'] ** 2 + shape['height'] ** 2) ** .5 * 10 / shape['dpi'] + .5) >= 42
            with self.subTest(board=board):
                self.assertEqual('dock' in shape['spacing'], 'dock' in shape['modules'] and large and not shape['inks'])

    def test_it_is_the_firmware_s_own_number(self):
        compiler = shutil.which(os.environ.get('CXX', 'clang++')) or shutil.which('g++')
        if not compiler:
            self.skipTest('no C++ compiler')
        core, cases = profiles.CORE.read_text(), []
        for board in profiles.BOARDS:
            shape, values = SHAPES[board], profiles.board_values(board)
            if 'dock' not in shape['spacing']:
                continue

            def line(font, size):
                return font_metrics.line_height(ROOT / font_metrics.font_file(core, font, values), shape['fonts'][size])
            fonts = [line('materialdesign_icons', 'icon'), line('materialdesign_icons_mini', 'icon_mini'), line('sublabel', 'sublabel')]
            for side, band in zip(('landscape', 'portrait'), shape['spacing']['dock']):
                at = shape['orientations'][side]
                cases.append((board, side, band, [shape['dpi'], at['width'], at['height'], shape['spacing']['margin'], shape['spacing']['gap'],
                                                  at['columns'], *fonts]))
        self.assertTrue(cases)
        rows = ', '.join('{' + ', '.join(map(str, case[3])) + '}' for case in cases)
        source = f'''#include "components/smart_display/dock_layout.h"
#include <cstdio>
int main() {{
  static const int cases[][9] = {{{rows}}};
  for (const auto &c : cases) {{
    ui::configure(c[0], "standard", c[1], c[2]);
    dock_layout::Glass g{{c[1], c[2], c[3], c[4], c[5], c[6], c[7], c[8]}};
    printf("%d %d\\n", dock_layout::band(g), dock_layout::large_enough());
  }}
}}
'''
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'band.cpp'
            path.write_text(source)
            subprocess.run([compiler, '-std=c++17', f'-I{ROOT}', str(path), '-o', str(Path(tmp) / 'band')], check=True)
            out = subprocess.run([str(Path(tmp) / 'band')], check=True, capture_output=True, text=True).stdout.splitlines()
        for (board, side, band, _), row in zip(cases, out, strict=True):
            self.assertEqual(f'{band} 1', row, f'{board} {side}')


if __name__ == '__main__':
    unittest.main()
