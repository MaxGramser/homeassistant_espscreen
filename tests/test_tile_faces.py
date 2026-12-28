"""The register of faces (components/smart_display/tile_faces_lvgl.h): a tile that draws itself is one row there and
nowhere else, and everything a card can draw into its layer has a name (tile_face.h)."""
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1] / 'components/smart_display'


def code(name):
    return re.sub(r'//[^\n]*', '', (ROOT / name).read_text())


class TileFaces(unittest.TestCase):
    def test_every_drawing_has_a_name_of_its_own(self):
        text = code('tile_face.h')
        drawn = re.findall(r'\b[A-Z][A-Z_]+\b', re.search(r'enum class Drawn : uint8_t \{(.*?)\};', text, re.S).group(1))
        named = dict(re.findall(r'case Drawn::([A-Z_]+): return "(\w*)";', text))
        self.assertEqual(sorted(named), sorted(drawn), 'name_of() names every Drawn once')
        self.assertEqual(len(set(named.values())), len(named), 'two drawings share a name')

    def test_a_face_is_drawn_by_the_register_alone(self):
        # A second ladder that asks for one tile after another is how a new face came to be forgotten in one of them.
        rows = re.findall(r'(?:drawn_by<|return )?([a-z_]+(?:_view|_face|_tiles|_host))::render(?:_tile)?\b', code('tile_faces_lvgl.h'))
        self.assertGreaterEqual(len(rows), 9)
        self.assertEqual(len(rows), len(set(rows)), 'a face stands in the register once')
        for path in ROOT.glob('*_lvgl.h'):
            if path.name == 'tile_faces_lvgl.h':
                continue
            for face in set(rows):
                self.assertNotRegex(code(path.name), rf'\b{face}::(render(_tile)?|card_tap|part_at)\(',
                                    f'{path.name} reaches {face} past the register (tile_faces_lvgl.h)')

    def test_what_a_face_keeps_goes_with_its_card(self):
        # A FaceState the card owns, never a pointer of a face's own in Widgets that someone has to free.
        self.assertNotRegex(code('widgets_lvgl.h'), r'_view::View \*|_face::View \*|plugin_host::Card \*')
        for path in ROOT.glob('*.cpp'):
            self.assertNotRegex(code(path.name), r'delete w\.', f'{path.name} frees what the card owns')


if __name__ == '__main__':
    unittest.main()
