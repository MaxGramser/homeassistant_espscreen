"""How good a screen's Wi-Fi is, and above all when the editor says nothing of it (screen_link.py)."""
import re
import sys
import unittest
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'screen_manager' / 'app'))
import screen_link  # noqa: E402
from screen_link import DAY, INTERVAL, MANY_FALLS, Link, ScreenLinks, bars  # noqa: E402

HOUR = 3600


def run(link, since, seconds, signal=-55, boot=1000, online=True):
    """Look every INTERVAL for that long; the time after it."""
    for now in range(int(since), int(since + seconds), INTERVAL):
        link.look(now, online, signal if online else None, boot if online else None)
    return int(since + seconds)


class Signal(unittest.TestCase):
    def test_bars_are_the_screens_own(self):
        header = (ROOT / 'components' / 'smart_display' / 'wifi_status.h').read_text()
        self.assertEqual(int(re.search(r'WEAK_DBM = (-\d+);', header)[1]), screen_link.WEAK_DBM)
        self.assertIn('return rssi >= -60 ? 4 : rssi >= -70 ? 3 : rssi >= WEAK_DBM ? 2 : 1;', header)
        self.assertEqual([bars(v) for v in (-40, -60, -61, -70, -71, -78, -79, -120)], [4, 4, 3, 3, 2, 2, 1, 1])
        self.assertEqual([bars(v) for v in (None, 0, 31, -127, -128)], [0] * 5)

    def test_weak_for_most_of_the_time_is_trouble(self):
        link = Link()
        now = run(link, 0, 6 * HOUR - 60, signal=-84)
        self.assertIsNone(link.trouble(now))  # not seen for long enough
        now = run(link, now, 120, signal=-84)
        self.assertEqual(link.trouble(now), 'weak')

    def test_a_weak_evening_is_not(self):
        link = Link()
        now = run(link, 0, 10 * HOUR, signal=-70)
        now = run(link, now, 8 * HOUR, signal=-82)
        self.assertIsNone(link.trouble(now))

    def test_it_is_over_once_the_screen_hangs_better(self):
        link = Link()
        now = run(link, 0, 12 * HOUR, signal=-84)
        now = run(link, now, 5 * HOUR, signal=-55)
        self.assertIsNone(link.trouble(now))


class Falls(unittest.TestCase):
    def fall(self, link, now, boot=1000):
        now = run(link, now, 40, online=False)
        return run(link, now, 10 * 60, boot=boot)

    def test_a_connection_that_keeps_falling_away_is_trouble(self):
        link, now = Link(), 0
        now = run(link, now, 300)
        for count in range(1, MANY_FALLS + 1):
            now = self.fall(link, now)
            self.assertEqual(link.told(now)['falls'], count)
            self.assertEqual(link.trouble(now), 'falls' if count >= MANY_FALLS else None)
        now = run(link, now, DAY)
        self.assertEqual((link.told(now)['falls'], link.trouble(now)), (0, None))

    def test_a_restart_is_no_fall(self):
        link, now = Link(), run(Link(), 0, 300)
        now = run(link, now, 300)
        for count in range(20):
            now = self.fall(link, now, boot=5000 + 700 * count)
        self.assertEqual(link.told(now)['falls'], 0)

    def test_the_new_boot_may_come_a_moment_later(self):
        link = Link()
        now = run(link, 0, 300)
        now = run(link, now, 40, online=False)
        now = run(link, now, 20, boot=1000)  # still what Home Assistant kept of the last time
        now = run(link, now, 600, boot=9000)
        self.assertEqual(link.told(now)['falls'], 0)

    def test_away_is_one_fall_however_long_or_ragged(self):
        link = Link()
        now = run(link, 0, 300)
        for _ in range(4):
            now = run(link, now, 40, online=False)
            now = run(link, now, 20)
        now = run(link, now, 600)
        self.assertEqual(link.told(now)['falls'], 1)


class Screens(unittest.TestCase):
    def test_from_home_assistants_states(self):
        registry = [{'entity_id': 'sensor.a_wifi_signal', 'original_name': 'Wifi Signal', 'platform': 'esphome', 'device_id': 'a'},
                    {'entity_id': 'sensor.a_last_boot', 'original_name': 'Last boot', 'platform': 'esphome', 'device_id': 'a'},
                    {'entity_id': 'sensor.x', 'original_name': 'Wifi Signal', 'platform': 'other', 'device_id': 'a'}]
        states = {'sensor.a_wifi_signal': {'state': '-62.0'}, 'sensor.x': {'state': '-90'},
                  'sensor.a_last_boot': {'state': datetime(2026, 12, 29, tzinfo=timezone.utc).isoformat()}}
        links = ScreenLinks()
        links.look(0, [{'device_id': 'a', 'online': True}, {'device_id': 'b', 'online': True}, {'online': True}], registry, states)
        self.assertEqual(links.told('a', 0), {'signal': -62, 'bars': 3, 'falls': 0, 'trouble': None, 'cable': None})
        self.assertEqual(links.told('b', 0), {'signal': None, 'bars': 0, 'falls': 0, 'trouble': None, 'cable': None})
        self.assertIsNone(links.told('c', 0))
        for word in ('unavailable', 'unknown', 'nan', 'inf', None):
            states['sensor.a_wifi_signal'] = {'state': word}
            links.look(5, [{'device_id': 'a', 'online': True}], registry, states)
            self.assertIsNone(links.told('a', 5)['signal'], word)

    def test_a_screen_on_its_cable_says_so_and_has_no_signal(self):
        package = (ROOT / 'packages/features/ethernet.yaml').read_text()
        self.assertIn('name: "Connection"', package)
        self.assertIn('"Ethernet, " + wifi_status::speed_text(link) : std::string("Wi-Fi")', package)
        registry = [{'entity_id': 'sensor.a_signal', 'original_name': 'Wifi Signal', 'platform': 'esphome', 'device_id': 'a'},
                    {'entity_id': 'sensor.a_way', 'original_name': 'Connection', 'platform': 'esphome', 'device_id': 'a'}]
        links, told = ScreenLinks(), []
        for now, way in enumerate(('Ethernet, 100 Mbit/s', 'Ethernet, ', 'Wi-Fi', 'unavailable')):
            states = {'sensor.a_signal': {'state': '-84'}, 'sensor.a_way': {'state': way}}
            links.look(now, [{'device_id': 'a', 'online': True}], registry, states)
            told.append((links.told('a', now)['cable'], links.told('a', now)['signal']))
        self.assertEqual(told, [('100 Mbit/s', None), ('', None), (None, -84), (None, -84)])
        links.look(9, [{'device_id': 'a', 'online': False}], registry, {'sensor.a_way': {'state': 'Ethernet, 100 Mbit/s'}})
        self.assertIsNone(links.told('a', 9)['cable'])

    def test_home_assistant_away_counts_for_nothing(self):
        links, registry = ScreenLinks(), []
        look = lambda now, online: links.look(now, [{'device_id': 'a', 'online': online}], registry, {})
        look(0, True); look(5, False)
        links.pause()
        for now in range(10, 200, 5):
            look(now, True)
        self.assertEqual(links.told('a', 200)['falls'], 0)


if __name__ == '__main__':
    unittest.main()
