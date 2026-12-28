"""A clock's seconds (docs/CLOCK_FACES.md, "Seconds"): which faces of the clock library show them, and how the app keeps
the clock tile's choice. The screensaver's choice is tests/test_screen_saver.py's.

The faces come from catalogue/screen.yaml `clock: {seconds}`, generated into the add-on, the editor and the firmware
(tile_catalogue::CLOCK_SECONDS). A tile keeps `"seconds": true` on a face that has them and nothing anywhere else.
"""
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'screen_manager/app'))
import catalogue  # noqa: E402
import core  # noqa: E402
import page_layout  # noqa: E402

FACES = ('analog', 'dial', 'fan', 'onedot', 'pride', 'stack', 'lcd')


def clock(options, entity='screen.clock'):
    return {'title': 'Home', 'tiles': [{'entity': entity, 'slot': 0, 'options': options}]}


class Faces(unittest.TestCase):
    def test_the_faces_with_hands_stack_and_lcd(self):
        self.assertEqual(tuple(catalogue.of_type('screen')['clock']['seconds']), FACES)
        self.assertEqual(core.CLOCK_SECONDS, FACES)
        header = (ROOT / 'components/smart_display/tile_catalogue.h').read_text()
        self.assertIn('CLOCK_SECONDS[] = {' + ', '.join(f'"{face}"' for face in FACES) + '};', header)


class Tile(unittest.TestCase):
    def test_kept_on_a_face_that_has_them(self):
        for face in FACES:
            out = core.validate_layout(clock({'display': face, 'seconds': True}))
            self.assertIs(out['tiles'][0]['options'].get('seconds'), True, face)

    def test_never_kept_elsewhere(self):
        for face in ('digital', 'ring', 'sun', 'words', 'wander', 'corner', 'flip'):
            out = core.validate_layout(clock({'display': face, 'seconds': True}))
            self.assertNotIn('seconds', out['tiles'][0]['options'], face)
        out = core.validate_layout(clock({'display': 'lcd', 'seconds': False}))
        self.assertNotIn('seconds', out['tiles'][0]['options'])
        out = core.validate_layout(clock({'seconds': True}, entity='sensor.temperature'))
        self.assertNotIn('seconds', out['tiles'][0].get('options', {}))
        with self.assertRaises(ValueError):
            core.validate_layout(clock({'display': 'lcd', 'seconds': 'yes'}))

    def test_an_event_sets_it(self):
        self.assertIs(core.tile_options({'seconds': 'on'})['seconds'], True)

    def test_the_editor_s_field(self):
        self.assertEqual(page_layout.APPEARANCE['clockSeconds'], 'seconds')


if __name__ == '__main__':
    unittest.main()
