"""The firmware preview's profiles (web/wasm/preview_profiles.py) against the boards they stand for.

The preview has a profile for every way a board is drawn: boards whose files resolve to the same fonts, pictures, frame
and boot bindings share one, and a board that differs in one of them has its own. So every board is drawn with its own
sizes, and with glyphs of its own bits a pixel (a glass of ink builds its letters and icons at 1, the compact look its
icons at 2). A board of 4 MB runs the lite tier of the firmware, whose cards differ, and is drawn by that build.
"""
import json
import sys
import unittest
from pathlib import Path

import yaml

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'web/wasm'))
sys.path.insert(0, str(ROOT / 'screen_manager/app'))
import drawn_text  # noqa: E402
import preview_profiles  # noqa: E402

SHAPES = json.loads((ROOT / 'screen_manager/app/boards.json').read_text())


class Profiles(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.made = preview_profiles.variants()
        cls.of = {board: profile for profile in cls.made for board in profile.boards}

    def test_every_board_has_a_profile_that_is_its_own_drawing(self):
        boards = {shape['board']: shape for entry, shape in SHAPES.items() if entry.startswith('checkout/')}
        self.assertEqual(set(self.of), set(boards))
        for board, shape in boards.items():
            profile = self.of[board]
            first = SHAPES[profile.entry]
            self.assertEqual((profile.dpi, profile.look, profile.tier), (shape['dpi'], shape['look'], shape['tier']), board)
            for key in ('icon_bpp', 'fonts', 'spacing', 'section'):
                self.assertEqual(shape.get(key), first.get(key), f'{board} is drawn as {first["board"]}, whose {key} differs')

    def test_a_key_names_one_profile(self):
        keys = [profile.key for profile in self.made]
        self.assertEqual(len(keys), len(set(keys)))
        for key in keys:
            self.assertRegex(key, r'^[a-z][a-z0-9_]*$', 'a key is a folder, a C++ namespace and a file')

    def test_every_text_font_draws_the_letters_of_every_language(self):
        """One set of fonts draws the screens of every language, where a screen carries its own language's letters
        alone: a Russian screen's names stood in the editor as boxes (GitHub #465)."""
        letters = set().union(*drawn_text.SCRIPT_GLYPHS.values())
        hebrew = drawn_text.SCRIPT_GLYPHS['hebrew']
        for profile in self.made:
            # Resolve the actual font entries. A glyph in a different role or a neighbouring YAML block cannot count.
            fonts = {item['id']: item for text in profile.drawn.fonts
                     for item in yaml.load(text, Loader=preview_profiles._Loader)['font'] if 'file' in item}
            for font in ('headline', 'watch_value', 'label', 'sublabel', 'sublabel_big'):
                with self.subTest(profile=profile.key, font=font):
                    self.assertIn(font, fonts)
                    own = fonts[font]
                    primary = ''.join(own['glyphs'])
                    extras = own.get('extras', [])
                    noto = ''.join(''.join(face['glyphs']) for face in extras
                                   if Path(face['file']).name.startswith('NotoSansHebrew-'))
                    combined = primary + ''.join(''.join(face['glyphs']) for face in extras)
                    self.assertFalse((letters - hebrew) - set(primary))
                    self.assertFalse(hebrew & set(primary))
                    self.assertEqual(set(noto), hebrew)
                    self.assertFalse(letters - set(combined))
                    self.assertCountEqual([char for char in combined if char in letters], letters)

    def test_a_glass_without_a_board_takes_the_one_tried_furthest(self):
        # The first profile of a density is the one a hand-sized preview screen gets (model/preview.ts profileOf).
        first = {}
        for profile in self.made:
            first.setdefault((profile.dpi, profile.look), profile)
        for (dpi, look), profile in first.items():
            if not profile.boards:
                continue
            status = lambda board: preview_profiles.TRIED.index(SHAPES[board]['catalog']['status'])
            others = [board for other in self.made if (other.dpi, other.look) == (dpi, look) for board in other.boards]
            self.assertEqual(min(map(status, profile.boards)), min(map(status, others)), f'{dpi} dpi')


if __name__ == '__main__':
    unittest.main()
