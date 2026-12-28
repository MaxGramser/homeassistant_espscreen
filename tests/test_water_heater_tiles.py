"""A water heater as a tile (firmware 0.72.0, wishlist 194): the thermostat's parts in degrees, its operation modes and its
away mode as Home Assistant has them (its 2026.12 core: water_heater/const.py, entity.py, icons.json, services.py; frontend:
more-info-water_heater.ts, hui-water-heater-operation-modes-card-feature.ts, hui-target-temperature-card-feature.ts).
tests/test_tile_controls.cpp checks the firmware's words, keys and actions; these keep the app in step with it and with
Home Assistant.
"""
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'screen_manager/app'))
import catalogue  # noqa: E402
import core  # noqa: E402
import ha_catalogue  # noqa: E402
import header_bar  # noqa: E402
import tile_icons  # noqa: E402

BOILER = {'state': 'eco', 'attributes': {
    'friendly_name': 'Boiler', 'operation_list': ['off', 'eco', 'electric'], 'operation_mode': 'eco', 'away_mode': 'off',
    'current_temperature': 48.5, 'temperature': 55, 'min_temp': 40, 'max_temp': 65, 'target_temp_low': None,
    'target_temp_high': None, 'temperature_unit': '°C', 'supported_features': 15}}


def message(units=None):
    return core.state_message(0, {'entity': 'water_heater.boiler', 'name': ''}, {'water_heater.boiler': BOILER}, units=units)


class TheApp(unittest.TestCase):
    def test_a_water_heater_is_a_tile_and_stays_in_the_top_bar(self):
        self.assertIn('water_heater', core.DOMAINS)
        self.assertEqual(catalogue.of_type('water_heater')['firmware'], '0.72.0')
        self.assertTrue(core.header_entity('water_heater.boiler'))

    def test_the_screen_gets_what_it_draws(self):
        a = message()['a']
        self.assertEqual((a['temperature'], a['current_temperature'], a['min_temp'], a['max_temp']), (55, 48.5, 40, 65))
        self.assertEqual((a['operation_list'], a['away_mode'], a['supported_features']), (['off', 'eco', 'electric'], 'off', 15))

    def test_without_a_step_it_steps_as_home_assistants_controls_do(self):
        self.assertEqual(message({'temperature': '°C'})['a']['target_temp_step'], 0.5)
        self.assertEqual(message({'temperature': '°F'})['a']['target_temp_step'], 1)

    def test_controls_follow_home_assistants_actions(self):
        controls = {control['key']: control for control in catalogue.of_type('water_heater')['controls']}
        self.assertEqual(list(controls), ['setpoint', 'mode', 'setpoint_mode'])
        self.assertEqual(controls['setpoint']['needs']['features'], ['TARGET_TEMPERATURE'])
        self.assertEqual(controls['mode']['needs']['features'], ['OPERATION_MODE'])
        # The flags are a water heater's own: its OPERATION_MODE is a thermostat's TARGET_TEMPERATURE_RANGE.
        self.assertEqual(catalogue.bits('water_heater', 'OPERATION_MODE'), catalogue.bits('climate', 'TARGET_TEMPERATURE_RANGE'))

    def test_a_mode_of_the_integrations_own_has_home_assistants_word(self):
        self.assertIn('water_heater', ha_catalogue.WORD_DOMAINS)

    def test_icons_and_colours_are_home_assistants(self):
        self.assertEqual(tile_icons.DEFAULTS['water_heater'], 'water-boiler')
        self.assertIn('water-boiler-off', tile_icons.BIG_GLYPHS)
        for icon in ('lightning-bolt', 'fire-circle', 'heat-wave', 'leaf', 'rocket-launch', 'finance', 'circle-medium', 'account-arrow-right'):
            self.assertIn(icon, tile_icons.GLYPHS)
        accent = lambda state: header_bar.accent('water_heater.a', {'state': state})
        self.assertEqual([accent(state) for state in ('eco', 'gas', 'high_demand', 'auto')],
                         [header_bar.GREEN, header_bar.ORANGE, header_bar.DEEP_ORANGE, header_bar.AMBER])
        for state in ('off', 'unknown', 'unavailable'):
            self.assertIsNone(accent(state))

    def test_its_line_has_no_action_to_show(self):
        self.assertEqual(core.LINE_PARTS['water_heater'], ('mode', 'target', 'now'))


if __name__ == '__main__':
    unittest.main()
