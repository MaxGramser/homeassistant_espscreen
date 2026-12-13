"""The active light mode must survive the catalogue's bounded state-message transport."""
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'screen_manager/app'))
from core import state_message, encode, drawn_controls  # noqa: E402

TILE = {'entity': 'light.desk', 'name': ''}


def message(attributes, state='on', tile=TILE):
    return state_message(0, tile, {tile['entity']: {'state': state, 'attributes': attributes}})


class LightColourMode(unittest.TestCase):
    def test_white_mode_with_hs_equivalent(self):
        attrs = {'supported_color_modes': ['hs', 'color_temp'], 'color_mode': 'color_temp',
                 'hs_color': [30, 45], 'color_temp_kelvin': 3200,
                 'min_color_temp_kelvin': 2200, 'max_color_temp_kelvin': 6500}
        self.assertEqual(message(attrs)['a'], attrs)

    def test_colour_mode_and_zero_saturation(self):
        for mode in ('hs', 'rgb', 'rgbw', 'rgbww', 'xy'):
            with self.subTest(mode=mode):
                attrs = {'color_mode': mode, 'hs_color': [210, 0]}
                msg = message(attrs)
                self.assertEqual(msg['a'], attrs)
                self.assertIn('"color_mode"', encode(msg))

    def test_old_screens_keep_their_wire_attributes(self):
        attrs = {'color_mode': 'color_temp', 'color_temp_kelvin': 3200, 'hs_color': [30, 45],
                 'brightness': 128, 'supported_color_modes': ['hs', 'color_temp']}
        legacy = {key: value for key, value in attrs.items() if key != 'color_mode'}
        for features in (frozenset(), {'light_presets'}, {'vertical_light'}, None):
            with self.subTest(features=features):
                msg = drawn_controls(message(attrs), features)
                self.assertEqual(msg['a'], attrs if features is None or 'vertical_light' in features else legacy)
        self.assertEqual(message(attrs)['a'], attrs)  # The editor's live state endpoint keeps the mode.

    def test_missing_mode_is_not_invented(self):
        for state in ('on', 'off', 'unavailable', 'unknown'):
            with self.subTest(state=state):
                self.assertNotIn('color_mode', message({'color_mode': None}, state)['a'])
                self.assertNotIn('color_mode', message({}, state)['a'])

    def test_non_light_does_not_get_new_attribute(self):
        tile = {'entity': 'sensor.desk', 'name': ''}
        self.assertNotIn('color_mode', message({'color_mode': 'hs'}, tile=tile)['a'])

    def test_unrelated_attributes_stay_filtered(self):
        self.assertEqual(message({'color_mode': 'hs', 'private_attribute': 'not sent'})['a'], {'color_mode': 'hs'})


if __name__ == '__main__':
    unittest.main()
