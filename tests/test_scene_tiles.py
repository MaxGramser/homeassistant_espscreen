"""A light as its glow and the weather as its sky (docs/SCENES.md): which screens have them, what any other is sent, and the
numbers a sky is drawn from."""
import json
import re
import sys
import unittest
from datetime import datetime, timedelta, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'screen_manager/app'))
import catalogue  # noqa: E402
import core  # noqa: E402
import weather_air  # noqa: E402

BOARDS = json.loads((ROOT / 'screen_manager/app/boards.json').read_text())
NOW = datetime(2026, 12, 16, 15, 20, tzinfo=timezone.utc)


def hours(*amounts, step=1, start=15):
    first = NOW.replace(hour=start, minute=0)
    return [{'datetime': (first + timedelta(hours=step * n)).isoformat(), 'precipitation': amount} for n, amount in enumerate(amounts)]


class TheScreens(unittest.TestCase):
    def test_every_board_but_the_lite_ones_has_the_module(self):
        for key, shape in BOARDS.items():
            if isinstance(shape, dict) and 'modules' in shape:
                with self.subTest(board=key):
                    self.assertEqual('scene_tiles' in shape['modules'], shape['tier'] != 'lite')

    def test_another_screen_gets_the_standard_tile(self):
        for domain, display, feature in (('light', 'glow', 'light_glow'), ('weather', 'sky', 'weather_sky'), ('scene', 'disc', 'scene_colours'), ('scene', 'colours', 'scene_colours')):
            self.assertEqual(catalogue.drawn_display(domain, display, {feature}), display)
            self.assertEqual(catalogue.drawn_display(domain, display, set()), 'standard')

    def test_it_is_a_choice_and_never_the_default(self):
        for domain in ('light', 'weather', 'scene'):
            self.assertEqual(catalogue.of_type(domain)['displays'][0]['key'], 'standard')
        kept = core.validate_layout({'title': '', 'tiles': [{'entity': 'light.a', 'name': '', 'slot': 0, 'options': {'display': 'glow'}}]})
        self.assertEqual(kept['tiles'][0]['options']['display'], 'glow')
        with self.assertRaises(ValueError):
            core.validate_layout({'title': '', 'tiles': [{'entity': 'switch.a', 'name': '', 'slot': 0, 'options': {'display': 'glow'}}]})

    def test_no_colour_is_written_outside_the_theme(self):
        for name in ('light_glow.h', 'weather_sky.h', 'weather_mood.h', 'module_scene_tiles.h', 'module_scene_tiles.cpp', 'scene_colours.h', 'module_scene_colours.h', 'module_scene_colours.cpp'):
            self.assertFalse(re.findall(r'0x[0-9A-Fa-f]{6}\b(?!u?\s*\))', (ROOT / 'components/smart_display' / name).read_text()), name)

    def test_a_sky_is_made_in_psram(self):
        """Its pixels are tests/test_scene_memory.cpp's; the object is this module's own (GitHub #631)."""
        text = (ROOT / 'components/smart_display/module_scene_tiles.cpp').read_text()
        self.assertIn('struct Weather : roomy::InPsram {', text)

    def test_what_grows_with_a_card_while_it_is_drawn_is_in_psram(self):
        """A weather chart keeps a height and a colour per pixel, a painted card what stands under its corners. As plain
        lists they grew by doubling in the memory inside the chip, in the middle of a draw: past 512 pixels a chart asked
        for 4096 bytes in one piece, and a screen short of it restarted."""
        chart = (ROOT / 'components/smart_display/weather_chart.h').read_text()
        for name, item in (('Heights', 'float'), ('Colors', 'uint32_t'), ('Conditions', 'std::string')):
            self.assertIn(f'using {name} = roomy::List<{item}>;', chart)
        for drawn in re.split(r'\ninline void (?=draw_week|draw_hours)', chart)[1:]:
            body = drawn.split('\n}\n')[0]
            self.assertNotRegex(body, r'std::vector<(float|uint32_t|std::string)> (ys|colors|conds)')
            for name in ('ys', 'colors'):
                self.assertLess(body.index(f'{name}.reserve('), body.index(f'{name}.push_back('))
        corners = (ROOT / 'components/smart_display/straight_paint.h').read_text().split('struct Corners {')[1]
        self.assertNotIn('std::vector', corners)

    def test_every_condition_of_home_assistant_is_drawn(self):
        """The fifteen of homeassistant/components/weather/const.py, by name in weather_mood.h."""
        text = (ROOT / 'components/smart_display/weather_mood.h').read_text()
        for word in ('clear-night', 'cloudy', 'exceptional', 'fog', 'hail', 'lightning', 'lightning-rainy', 'partlycloudy', 'pouring', 'rainy',
                     'snowy', 'snowy-rainy', 'sunny', 'windy', 'windy-variant'):
            self.assertIn(f's == "{word}"', text)


class TheNumbers(unittest.TestCase):
    def test_every_unit_becomes_one(self):
        for value, unit, expected in ((36, 'km/h', 10), (10, 'm/s', 10), (22.37, 'mph', 10), (19.44, 'kn', 10), (9, 'Beaufort', 23)):
            self.assertEqual(weather_air.of({'wind_speed': value, 'wind_speed_unit': unit}, now=NOW)['w'], expected, unit)
        self.assertNotIn('w', weather_air.of({'wind_speed': 4, 'wind_speed_unit': 'furlongs'}, now=NOW))
        self.assertEqual(weather_air.of({'temperature': 95, 'temperature_unit': '°F'}, now=NOW)['t'], 35)

    def test_a_gust_counts_for_the_wind(self):
        self.assertEqual(weather_air.of({'wind_speed': 8, 'wind_gust_speed': 24, 'wind_speed_unit': 'm/s'}, now=NOW)['w'], 18)

    def test_the_rain_is_this_hours(self):
        self.assertEqual(weather_air.rain(hours(0.3, 9), 'mm', NOW), 0.3)
        self.assertAlmostEqual(weather_air.rain(hours(0.1), 'in', NOW), 2.54)
        self.assertEqual(weather_air.rain(hours(6, 3, step=3), 'mm', NOW), 2)
        self.assertIsNone(weather_air.rain(hours(4, start=18), 'mm', NOW))
        self.assertIsNone(weather_air.rain([{'datetime': 'soon', 'precipitation': 1}, None, 4], 'mm', NOW))

    def test_what_is_not_said_is_left_out(self):
        self.assertEqual(weather_air.of({}, now=NOW), {})
        self.assertEqual(weather_air.of({'cloud_coverage': None, 'uv_index': 'high', 'wind_bearing': True}, now=NOW), {})

    def test_only_a_sky_is_sent_them(self):
        states = {'weather.a': {'state': 'rainy', 'attributes': {'cloud_coverage': 91.4}}, 'sun.sun': {'attributes': {
            'next_rising': '2026-12-17T07:45:00+00:00', 'next_setting': '2026-12-16T15:29:00+00:00'}}}
        tile = {'entity': 'weather.a', 'options': {'display': 'sky'}}
        sent = core.extras(tile, states, None, timezone.utc, hours(1.2), now=NOW)
        self.assertEqual((sent['air'], sent['rise'], sent['set']), ({'r': 1.2, 'c': 91}, '07:45', '15:29'))
        self.assertEqual(core.extras(tile, states, None, timezone.utc, now=NOW)['air'], {'c': 91})
        self.assertIsNone(core.extras({'entity': 'weather.a', 'options': {}}, states, None, timezone.utc, now=NOW))


if __name__ == '__main__':
    unittest.main()
