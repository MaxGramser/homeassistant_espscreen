"""A button's icon keeps its own font, whatever the glyph (docs/ICONS.md, "An icon in its circle"; GitHub #565).

`center_icon` (runtime_tiles.h) takes the keys' smaller icon font for a glyph whose ink reaches past a share of its box,
and a button gives its icon a box wide enough that this never happens (`icon_box`, button_view.cpp). Both numbers are
read from the firmware as they stand, and the ink is what ESPHome builds: its own `glyph_to_glyphinfo`, at the add-on's
version, since another builds some boxes a pixel apart. tools/check.sh and CI have that ESPHome.
"""
import re
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tests'))
from firmware_sources import runtime_source  # noqa: E402
from test_editor_parity import core, need  # noqa: E402
import tile_icons  # noqa: E402

DOCKERFILE = ROOT / 'screen_manager/Dockerfile'
TTF = ROOT / 'fonts/materialdesignicons-webfont.ttf'


def esphome():
    """ESPHome's glyph_to_glyphinfo at the add-on's version, and the icon font's FreeType face."""
    wanted = re.search(r'^FROM ghcr\.io/esphome/esphome:(\d+\.\d+\.\d+)', DOCKERFILE.read_text(), re.M)[1]
    try:
        from esphome.components.font import glyph_to_glyphinfo
        from esphome.const import __version__
        import freetype
    except ImportError:
        need(None, f'ESPHome {wanted} (pip install esphome=={wanted})')
    if __version__ != wanted:
        need(None, f'ESPHome {wanted}, the add-on\'s (this is {__version__})')
    return glyph_to_glyphinfo, freetype.Face(str(TTF))


def widest(upm):
    """The icons whose outline has a diagonal of 1.25 em or more. A box is the outline to a pixel or two a side (hinting,
    the bits a pixel), so among every icon of the font only these can come near the button's limit."""
    return {code for code, x0, y0, x1, y1 in tile_icons.mdi().values() if (x1 - x0) ** 2 + (y1 - y0) ** 2 >= (1.25 * upm) ** 2}


class OneSizeOnEveryButton(unittest.TestCase):
    def test_no_glyph_steps_down_on_a_key(self):
        glyph_to_glyphinfo, face = esphome()
        view = (ROOT / 'components/smart_display/button_view.cpp').read_text()
        times = int(re.search(r'inline int icon_box\(int ih\) \{ return ih \* (\d+); \}', view)[1])
        center_icon = re.search(r'inline void center_icon\(lv_obj_t \*icon\) \{.*?\n\}', runtime_source(), re.S)[0]
        share = int(re.search(r'const int limit = side \* (\d+) / 100;', center_icon)[1])
        # The fixed set and the widest of the icons a screen can take of its own, at every board's icon fonts.
        codes = sorted({code.upper() for code in tile_icons.GLYPHS.values()} | widest(face.units_per_EM))
        self.assertGreater(len(codes), len(tile_icons.GLYPHS))
        faces = sorted({(board['fonts'][name], board['icon_bpp']) for board in core.SHAPES.values() for name in ('icon', 'icon_mini')})
        for size, bpp in faces:
            limit, down = size * times * share // 100, []
            for code in codes:
                ink = glyph_to_glyphinfo(chr(int(code, 16)), face, size, bpp)
                if ink.width ** 2 + ink.height ** 2 > limit ** 2:
                    down.append(code)
            self.assertEqual(down, [], f'{size} px at {bpp} bits a pixel')


if __name__ == '__main__':
    unittest.main()
