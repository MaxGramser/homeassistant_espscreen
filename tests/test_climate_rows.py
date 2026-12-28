"""The lists a thermostat's card shows as rows (firmware 0.73.0): the app sends every fan speed, swing and mode the
card can list, not the first eight, and keeps each list within the bytes the screen accepts (core.ROW_LISTS)."""
import json
import re
import sys
import unittest
from pathlib import Path

from firmware_sources import receiver_source

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'screen_manager/app'))
from core import ROW_LIST_BYTES, ROW_LIST_MOST, encode, state_message  # noqa: E402

TILE = {'entity': 'climate.airco', 'name': ''}
FAN, SWING = 8, 32   # ClimateEntityFeature.FAN_MODE, SWING_MODE


def climate(**attributes):
    return {'climate.airco': {'state': 'cool', 'attributes': {'supported_features': FAN | SWING, 'hvac_modes': ['off', 'cool'],
                                                              **attributes}}}


def packed(values):
    return len(json.dumps(values, ensure_ascii=False, separators=(',', ':')).encode())


class ClimateRows(unittest.TestCase):
    def test_nine_fan_speeds_reach_the_screen(self):
        speeds = [str(n) for n in range(1, 10)]
        a = state_message(0, TILE, climate(fan_modes=speeds, fan_mode='9'))['a']
        self.assertEqual(a['fan_modes'], speeds, 'all nine, in the order Home Assistant gives them')
        self.assertEqual(a['fan_mode'], '9')

    def test_swings_and_a_humidifiers_modes_too(self):
        swings = [f'Position {n}' for n in range(1, 12)]
        self.assertEqual(state_message(0, TILE, climate(swing_modes=swings))['a']['swing_modes'], swings)
        modes = ['normal', 'eco', 'away', 'boost', 'comfort', 'home', 'sleep', 'auto', 'baby']
        states = {'humidifier.dry': {'state': 'on', 'attributes': {'supported_features': 1, 'available_modes': modes}}}
        self.assertEqual(state_message(0, {'entity': 'humidifier.dry', 'name': ''}, states)['a']['available_modes'], modes)

    def test_a_long_list_stops_where_the_screen_still_keeps_it(self):
        # The screen drops a list longer than 512 bytes whole (runtime_tiles::list): the app sends the most that fits.
        long_words = [f'Fan speed number {n} of a very long list' for n in range(80)]
        message = state_message(0, TILE, climate(fan_modes=long_words, swing_modes=long_words))
        for key in ('fan_modes', 'swing_modes'):
            sent = message['a'][key]
            self.assertTrue(0 < len(sent) <= ROW_LIST_MOST)
            self.assertLessEqual(packed(sent), ROW_LIST_BYTES)
            self.assertGreater(packed(long_words[:len(sent) + 1]), ROW_LIST_BYTES, 'not one item fewer than fits')
            self.assertEqual(sent, long_words[:len(sent)])
        self.assertLessEqual(len(encode(message).encode()), 4096, 'the whole message still fits')
        many = [str(n) for n in range(100)]
        self.assertEqual(len(state_message(0, TILE, climate(fan_modes=many))['a']['fan_modes']), ROW_LIST_MOST)

    def test_other_lists_keep_their_bounds(self):
        states = {'light.a': {'state': 'on', 'attributes': {'supported_color_modes': [f'mode{n}' for n in range(12)]}}}
        self.assertEqual(len(state_message(0, {'entity': 'light.a', 'name': ''}, states)['a']['supported_color_modes']), 8)

    def test_the_bounds_are_the_firmwares(self):
        controls = (ROOT / 'components/smart_display/tile_controls.h').read_text()
        self.assertEqual(int(re.search(r'CLIMATE_ROW_MOST\s*=\s*(\d+)', controls).group(1)), ROW_LIST_MOST)
        receiver = receiver_source()
        body = re.search(r'inline std::string list\(JsonVariant value\) \{(.*?)\n\}', receiver, re.S).group(1)
        self.assertEqual(int(re.search(r'out\.size\(\) <= (\d+)', body).group(1)), ROW_LIST_BYTES)


if __name__ == '__main__':
    unittest.main()
