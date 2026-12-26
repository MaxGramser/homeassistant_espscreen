"""A tile drawn from sensors goes to its screen at most once every few seconds (screen_manager/app/value_pace.py,
GitHub #539). When this fails, read the head of value_pace.py: what is paced, and why a quiet tile still goes at once."""
import importlib.util
import sys
import tempfile
import time
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'screen_manager' / 'app'))

from value_pace import ValuePace  # noqa: E402

TILE, CARD, BAR = ('text.wall', 0), ('text.wall', 1), ('text.wall', 'bar', 0)


class ValuePaceTest(unittest.TestCase):
    def test_a_quiet_tile_goes_at_once(self):
        pace = ValuePace(5)
        self.assertTrue(pace.go(TILE, {'sensor.power'}, 100.0))
        self.assertEqual(pace.beat(100.0), (set(), None))

    def test_a_tile_that_just_went_waits_for_its_beat(self):
        pace = ValuePace(5)
        pace.go(TILE, {'sensor.power'}, 100.0)
        self.assertFalse(pace.go(TILE, {'sensor.power'}, 101.0))
        self.assertFalse(pace.go(TILE, {'sensor.power'}, 103.0))
        self.assertEqual(pace.beat(104.0), (set(), 105.0))
        # Its beat: its sensor counts as changed once more, and the tile goes with the last value.
        self.assertEqual(pace.beat(105.0), ({'sensor.power'}, None))
        self.assertTrue(pace.go(TILE, {'sensor.power'}, 105.0))
        self.assertFalse(pace.go(TILE, {'sensor.power'}, 106.0))
        self.assertEqual(pace.beat(106.0), (set(), 110.0))

    def test_what_a_finger_controls_is_never_paced(self):
        pace = ValuePace(5)
        for moment in (100.0, 100.3, 100.6):
            self.assertTrue(pace.go(TILE, {'light.desk'}, moment))
        # A lamp's change goes even when a sensor on the same card changed with it.
        self.assertTrue(pace.go(TILE, {'light.desk', 'sensor.power'}, 100.9))

    def test_a_card_of_many_sensors_has_one_beat(self):
        pace = ValuePace(5)
        # The energy card: its sensors take turns, each of them quiet on its own; the card goes once a beat.
        self.assertTrue(pace.go(CARD, {'sensor.solar'}, 100.0))
        self.assertFalse(pace.go(CARD, {'sensor.grid'}, 101.6))
        self.assertFalse(pace.go(CARD, {'sensor.battery'}, 103.2))
        self.assertEqual(pace.beat(105.0), ({'sensor.grid', 'sensor.battery'}, None))
        self.assertTrue(pace.go(CARD, {'sensor.grid', 'sensor.battery'}, 105.0))

    def test_tiles_and_bars_keep_beats_of_their_own(self):
        pace = ValuePace(5)
        pace.go(TILE, {'sensor.power'}, 100.0)
        self.assertTrue(pace.go(BAR, {'sensor.power'}, 102.0))
        self.assertTrue(pace.go(CARD, {'sensor.power'}, 102.0))
        self.assertFalse(pace.go(TILE, {'sensor.power'}, 102.0))

    def test_a_tile_drawn_for_nothing_that_changed_goes(self):
        # A forecast or a calendar that is due draws its tile without a change: never held.
        pace = ValuePace(5)
        pace.go(TILE, {'sensor.power'}, 100.0)
        self.assertTrue(pace.go(TILE, set(), 101.0))

    def test_a_chatty_sensor_goes_once_a_beat(self):
        pace = ValuePace(5)
        sent = 0
        for tick in range(240):  # a minute of reports, a pass every 0.25 s
            now = 100.0 + tick * 0.25
            again, _ = pace.beat(now)
            sent += pace.go(TILE, {'sensor.power'} | again, now)
        self.assertLessEqual(sent, 13)


@unittest.skipUnless(importlib.util.find_spec('aiohttp'), 'Run using .venv-portal/bin/python for server tests')
class ManagerPaces(unittest.IsolatedAsyncioTestCase):
    async def test_a_sensor_tile_waits_and_a_lamp_does_not(self):
        from manager_fixtures import with_screen_grid
        from manager import Manager
        import test_scaling
        with tempfile.TemporaryDirectory() as tmp:
            m = Manager(with_screen_grid(test_scaling.fake_ha()), Path(tmp) / 'screens.json')
            m.save('text.screen', {'title': 'Office 1', 'tiles': [{'entity': 'sensor.t', 'name': ''}, {'entity': 'light.a', 'name': ''}]})
            layout, sent = m.layouts['text.screen'], m.ha.messages
            await m.sync_one('text.screen', layout, dirty=set())
            sent.clear()
            states = lambda: [(msg.get('entity'), msg.get('state')) for _, msg, _ in sent if msg['op'] == 'state']  # noqa: E731
            m.ha.states['sensor.t']['state'] = '22.0'
            await m.sync_one('text.screen', layout, dirty={'sensor.t'})
            self.assertEqual(states(), [('sensor.t', '22.0')], 'a quiet sensor goes at once')
            sent.clear()
            m.ha.states['sensor.t']['state'] = '22.5'
            await m.sync_one('text.screen', layout, dirty={'sensor.t'})
            self.assertEqual(states(), [], 'within its beat it waits')
            m.ha.states['light.a']['state'] = 'off'
            await m.sync_one('text.screen', layout, dirty={'light.a'})
            self.assertEqual(states(), [('light.a', 'off')], 'a lamp never waits')
            sent.clear()
            # The sync loop is woken for the beat, and the beat brings the sensor's last value.
            m.ha.dirty = set()
            m.take_dirty()  # the first pass sees the registry and draws everything
            self.assertEqual(m.take_dirty(), set())
            self.assertIsNotNone(m._pace_wake)
            again, _ = m.value_pace.beat(time.monotonic() + 6)
            await m.sync_one('text.screen', layout, dirty=again)
            self.assertEqual(states(), [('sensor.t', '22.5')])
            m._pace_wake.cancel()


if __name__ == '__main__':
    unittest.main()
