"""The letters of a theme as the app draws them (theme_letters.py): what they add to a board's flash, and the pack the editor's
preview reads. Needs FreeType, which ESPHome's own Python has."""
import importlib.util
import struct
import sys
import unittest
from pathlib import Path

import yaml

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'screen_manager/app'))
import theme_letters  # noqa: E402
import theming  # noqa: E402


def theme(name):
    """Its figures and its font files."""
    said, _ = theming.document(yaml.safe_load((ROOT / f'packages/themes/{name}/theme.yaml').read_text()))
    return said, {weight: ROOT / 'packages/themes' / name / file.replace('${THEME_DIR}/', '')
                  for weight, file in theme_letters.fonts_named(said).items()}


@unittest.skipUnless(importlib.util.find_spec('freetype'), 'FreeType draws the letters')
class Letters(unittest.TestCase):
    def test_what_they_add_to_a_board(self):
        def adds(name, board, **figures):
            said, fonts = theme(name)
            return theme_letters.growth(board, {**said, **figures}, fonts)
        for name in ('paper', 'synth'):
            for board in ('cyd', 'cyd9342', 'hosyond40'):
                self.assertLess(adds(name, board), 8 * 1024, (name, board))
        self.assertGreater(adds('paper', 'cyd', THEME_TEXT_SIZE='1.4'), adds('paper', 'cyd') + 4 * 1024)
        self.assertIsNone(adds('paper', 'no_board'))

    def test_what_a_font_lacks(self):
        for name in ('paper', 'synth'):
            self.assertEqual(theme_letters.lacking(theme(name)[1], ''), '')
        # An icon is never lacking, a letter is.
        icons = theme('synth')[1]['icons']
        self.assertEqual(theme_letters.lacking({'icons': theme('paper')[1]['text']}, ''), '')
        self.assertIn('A', theme_letters.lacking({'text': icons}, ''))

    def test_the_pack_is_whole(self):
        for name in ('paper', 'synth'):
            pack = theme_letters.pack('cyd', *theme(name))
            magic, fonts = struct.unpack_from('<II', pack)
            self.assertEqual(magic, theme_letters.MAGIC)
            # Every font of the screen this theme has one for: paper keeps the standard icons.
            has = theme_letters.fonts_named(theme(name)[0])
            self.assertEqual(fonts, sum(weight in has for _, _, weight, _ in theme_letters.data()['profiles']['cyd']['fonts'].values()))
            at, end = 8, len(pack)
            self.assertTrue(all(len(font) < theme_letters.NAME for font in theme_letters.data()['profiles']['cyd']['fonts']))
            for _ in range(fonts):
                bits, count = struct.unpack_from('<2i', pack, at + theme_letters.NAME + 20)
                at += theme_letters.NAME + 28
                for _ in range(count):
                    _, place, _, _, _, wide, high = struct.unpack_from('<II5i', pack, at)
                    self.assertLessEqual(place + (wide * high * bits + 7) // 8, end)
                    at += 28


@unittest.skipUnless(importlib.util.find_spec('esphome'), "the component is ESPHome's")
class Icons(unittest.TestCase):
    def test_an_icon_the_theme_lacks_is_the_standard_one(self):
        sys.path.insert(0, str(ROOT))
        import esphome.final_validate as fv
        from esphome.components import font

        from components import smart_display
        theirs = {'type': 'local', 'path': str(theme('synth')[1]['icons'])}
        font.FONT_CACHE[theirs] = theirs['path']
        # A bulb, which synth draws, and the microphone a board with sound adds, which it does not.
        bulb, microphone = '\U000F0335', '\U000F036D'
        icons = {'file': {'path': 'fonts/materialdesignicons-webfont.ttf'}, 'glyphs': [bulb, microphone], 'extras': []}
        bulbs = {'file': {'path': 'fonts/materialdesignicons-webfont.ttf'}, 'glyphs': [bulb], 'extras': []}
        words = {'file': {'path': 'fonts/Roboto-400.ttf'}, 'glyphs': ['A'], 'extras': []}
        token = fv.full_config.set({'font': [icons, bulbs, words]})
        try:
            smart_display._theme_icons({'icon_font': None})
            self.assertEqual(icons['extras'], [])
            smart_display._theme_icons({'icon_font': theirs})
        finally:
            fv.full_config.reset(token)
        self.assertEqual(icons['glyphs'], [microphone])
        self.assertEqual(icons['extras'], [{'file': theirs, 'glyphs': [bulb]}])
        # A face the theme draws whole is the theme's font, line and all.
        self.assertEqual(bulbs, {'file': theirs, 'glyphs': [bulb], 'extras': []})
        self.assertEqual((words['glyphs'], words['extras']), (['A'], []))


if __name__ == '__main__':
    unittest.main()
