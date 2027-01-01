"""What a robot vacuum asks of its people (screen_manager/app/vacuum_notices.py): read from its device and its dock's, one
notice for one meaning, the gravest first, in the screen's language, and never more than a message holds."""
import importlib.util
import json
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'screen_manager/app'))
import i18n
import vacuum_notices

ROBOT = 'vacuum.robot'
ALL = 4 | 8 | 16 | 512 | 8192  # PAUSE, STOP, RETURN_HOME, LOCATE, START


def home(state, *rows, features=ALL, **attrs):
    """(registry entries, states) of a robot and what else is on its device: (entity, translation key, state, attributes)."""
    entries = [{'entity_id': ROBOT, 'device_id': 'dev', 'translation_key': None}]
    states = {ROBOT: {'state': state, 'attributes': {'supported_features': features, **attrs}}}
    for entity, key, value, *more in rows:
        entries.append({'entity_id': entity, 'device_id': 'dev', 'translation_key': key})
        states[entity] = {'state': value, 'attributes': more[0] if more else {}}
    return entries, states


PROBLEM = {'device_class': 'problem'}
SHORT = ('binary_sensor.robot_water', 'water_shortage', 'on', PROBLEM)


def said(entries, states, **more):
    return [(row[0], row[2]) for row in vacuum_notices.rows(ROBOT, entries, states, **more)]


class Notices(unittest.TestCase):
    def test_a_robot_without_wishes_says_nothing(self):
        entries, states = home('docked', ('binary_sensor.robot_water', 'water_shortage', 'off', PROBLEM), ('sensor.robot_error', 'vacuum_error', 'none'),
                               ('binary_sensor.robot_mop', 'mop_attached', 'on', {'device_class': 'connectivity'}), ('sensor.robot_filter', 'filter_time_left', '1200'),
                               ('sensor.robot_last_error', None, 'robot_trapped'))
        self.assertIsNone(vacuum_notices.payload(ROBOT, entries, states))

    def test_an_empty_tank_and_a_worn_filter(self):
        entries, states = home('docked', SHORT, ('sensor.robot_filter', 'filter_time_left', '-430327', {'unit_of_measurement': 's'}))
        block = vacuum_notices.payload(ROBOT, entries, states)
        self.assertEqual(block['t'], 'Notices')
        self.assertEqual([(r[0], r[2], r[3], r[4]) for r in block['l']],
                         [(1, 'Water tank empty', "Fill the robot's water tank", ''), (2, 'Filter', '119 hours of use over', '')])

    def test_a_unit_someone_chose_and_a_percentage(self):
        self.assertEqual(vacuum_notices.rows(ROBOT, *home('docked', ('sensor.a', 'filter_time_left', '-2', {'unit_of_measurement': 'h'})))[0][3], '2 hours of use over')
        self.assertEqual(vacuum_notices.rows(ROBOT, *home('docked', ('sensor.a', 'lifespan_filter', '0', {'unit_of_measurement': '%'})))[0][3], 'Due now')

    def test_a_full_dock_says_each_thing_once_and_offers_what_home_assistant_can_do(self):
        entries, states = home('docked', SHORT, ('sensor.dock_error', 'dock_error', 'water_empty'), ('binary_sensor.dock_clean', 'clean_box_empty', 'on', PROBLEM),
                               ('binary_sensor.dock_dirty', 'dirty_box_full', 'on', PROBLEM), ('binary_sensor.robot_bin', 'bin_full', 'on'),
                               ('button.dock_empty', 'empty_dustbin', 'unknown'), ('sensor.robot_side', 'side_brush_time_left', '-3600', {'unit_of_measurement': 's'}),
                               ('button.robot_reset', 'reset_side_brush_consumable', 'unknown'))
        rows = vacuum_notices.rows(ROBOT, entries, states)
        self.assertEqual([(r[0], r[2], r[4], r[5]) for r in rows], [(1, 'Out of water', '', ''), (1, 'Dirty water full', '', ''),
                         (1, 'Dustbin full', 'button.dock_empty', 'Empty'), (2, 'Side brush', 'button.robot_reset', 'Done')])
        states[ROBOT]['state'] = 'paused'
        self.assertEqual(vacuum_notices.rows(ROBOT, entries, states)[2][4], '', 'only in its dock can it be emptied there')

    def test_a_stuck_robot_says_where_and_can_be_found(self):
        entries, states = home('error', SHORT, ('sensor.robot_error', 'vacuum_error', 'robot_trapped'))
        first = vacuum_notices.rows(ROBOT, entries, states, room='Kitchen')[0]
        self.assertEqual((first[0], *first[2:]), (0, 'Stuck', 'Kitchen · Set the robot free', 'locate', 'Find'))
        states[ROBOT]['attributes']['supported_features'] = ALL & ~512
        self.assertEqual(vacuum_notices.rows(ROBOT, entries, states)[0][4:], [ROBOT, 'Resume'])

    def test_an_error_always_has_a_notice(self):
        self.assertEqual(said(*home('error')), [(0, 'Stopped')])
        self.assertEqual(said(*home('error', error='Wheel dropped')), [(0, 'Wheel dropped')])
        self.assertEqual(said(*home('error', ('sensor.robot_error', 'error', '104', {'description': 'Wheels are abnormal'}))), [(0, 'Wheels are abnormal')])
        self.assertEqual(said(*home('docked', ('sensor.robot_error', 'error', '100', {'description': 'NoError'}))), [])
        self.assertEqual(said(*home('error', ('sensor.robot_error', 'vacuum_error', 'lidar_blocked'))), [(0, 'Lidar blocked')], 'one we have no words for')

    def test_a_robot_that_is_away_a_disabled_entity_and_another_problem(self):
        self.assertEqual(said(*home('unavailable', SHORT)), [])
        entries, states = home('docked', SHORT, ('binary_sensor.robot_odd', None, 'on', {**PROBLEM, 'friendly_name': 'Robot Odd thing'}))
        entries[1]['disabled_by'] = 'user'
        self.assertEqual([level for level, _ in said(entries, states)], [1])

    def test_every_language_has_its_words_and_the_worst_robot_fits(self):
        rows = [('sensor.e', 'vacuum_error', 'main_brush_jammed'), ('sensor.d', 'dock_error', 'duct_blockage'), *[
            (f'binary_sensor.{key}', key, 'on', PROBLEM) for key in vacuum_notices.PROBLEMS], *[(f'sensor.{key}', key, '-9999999') for key in vacuum_notices.CARE]]
        for language in i18n.TRANSLATIONS.data:
            token = i18n.SCREEN.set({**(i18n.SCREEN.get() or {}), 'language': language})
            try:
                block = vacuum_notices.payload(ROBOT, *home('error', *rows))
            finally:
                i18n.SCREEN.reset(token)
            self.assertEqual(len(block['l']), vacuum_notices.MOST)
            self.assertNotIn('vacuum_notice', json.dumps(block))
            self.assertLess(len(json.dumps(block, ensure_ascii=False).encode()), 1700, language)
        short = vacuum_notices.fitted(block, {'rooms': 'x' * 2600})
        self.assertLess(len(short['l']), len(block['l']))
        self.assertEqual(short['l'][0], block['l'][0], 'the gravest stays')
        self.assertIsNone(vacuum_notices.fitted(block, {'rooms': 'x' * 3400}))


@unittest.skipUnless(importlib.util.find_spec('aiohttp'), 'needs aiohttp')
class Dock(unittest.IsolatedAsyncioTestCase):
    def manager(self, tmp, dock):
        from home_assistant import HomeAssistant
        from manager import Manager
        entries, states = home('docked', ('binary_sensor.dock_dirty', 'dirty_box_full', 'on', PROBLEM))
        entries[1]['device_id'] = 'dock'
        ha = HomeAssistant(None, 'http://supervisor/core/api', 'token')
        ha.registry, ha.states, ha.areas, ha.floors = entries, states, [], []
        ha.devices = [{'id': 'dev', 'name': 'Robot', 'identifiers': [['roborock', 'abc']]}, {'id': 'dock', 'name': 'Robot Dock', **dock}]
        return Manager(ha, Path(tmp) / 'screens.json')

    async def test_the_dock_counts_where_it_is_a_device_of_its_own(self):
        for dock, found in (({'identifiers': [['roborock', 'abc_dock']]}, True), ({'identifiers': [['x', 'y']], 'via_device_id': 'dev'}, True),
                            ({'identifiers': [['roborock', 'other_dock']]}, False)):
            with tempfile.TemporaryDirectory() as tmp:
                m = self.manager(tmp, dock)
                self.assertEqual(bool(m.robot_notices(ROBOT)), found, dock)
                self.assertEqual('binary_sensor.dock_dirty' in m.related_entities({'entity': ROBOT}), found, 'its change sends the tile again')


if __name__ == '__main__':
    unittest.main()
