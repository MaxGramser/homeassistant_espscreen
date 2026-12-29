"""The layout sensor of a screen that is off (manager/layouts.py publish_layouts): Home Assistant forgets a state the app
made once it restarts, and the screen says no device name then, yet its sensor comes back as it was."""
import importlib.util
from pathlib import Path
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'screen_manager/app'))
from firmware import Firmware  # noqa: E402

HAS_AIOHTTP = importlib.util.find_spec('aiohttp') is not None
if HAS_AIOHTTP:
    from manager import Manager
    from manager_fixtures import with_screen_grid
    from test_scaling import fake_ha

INBOX, SENSOR = 'text.screen', 'sensor.esp_screens_office_1'


@unittest.skipUnless(HAS_AIOHTTP, 'Run using .venv-portal/bin/python for server tests')
class LayoutSensor(unittest.IsolatedAsyncioTestCase):
    def start(self, folder, online):
        """The app as it starts, with every state it publishes in `ha.published`."""
        ha = with_screen_grid(fake_ha(firmware='0.83.0'))
        ha.published = []

        async def set_state(entity_id, state, attributes):
            ha.published.append((entity_id, state, attributes))
        ha.set_state = set_state
        self.turn(ha, online)
        manager = Manager(ha, Path(folder) / 'screens.json')
        manager.firmware = Firmware(Path(folder) / 'esphome', Path(folder) / 'data')
        return manager

    def turn(self, ha, online):
        """The screen on or off, as Home Assistant says it: off, nothing of the screen has a state."""
        if not hasattr(ha, 'said'):
            ha.said = {item['entity_id']: ha.states[item['entity_id']] for item in ha.registry if item.get('device_id') == 'd1'}
        ha.states = {**ha.states, **(ha.said if online else {entity: {'state': 'unavailable'} for entity in ha.said})}

    def spoken_with(self, manager):
        """The screen answered this app once: the end of probe_pages()."""
        screen = manager.screen(INBOX)
        sender = manager.page_sender(INBOX, screen)
        sender.protocol = 2
        manager.page_capabilities.remember(INBOX, screen, sender)

    def save(self, manager):
        manager.save(INBOX, {'title': 'Office 1', 'tiles': [{'entity': 'light.a', 'name': ''}, {'entity': 'light.b', 'name': ''}]})

    async def test_it_is_back_after_a_restart_while_the_screen_is_off(self):
        with tempfile.TemporaryDirectory() as folder:
            manager = self.start(folder, online=True)
            self.save(manager)
            self.spoken_with(manager)
            await manager.publish_layouts()
            before = manager.ha.published
            self.assertEqual([entity for entity, _, _ in before], [SENSOR])
            # The app and Home Assistant start again, with the screen off.
            manager = self.start(folder, online=False)
            self.assertIsNone(manager.screen(INBOX)['node'])
            await manager.publish_layouts()
            self.assertEqual(manager.ha.published, before)
            self.assertEqual([tile['entity'] for tile in before[0][2]['tiles']], ['light.a', 'light.b'])

    async def test_a_screen_that_goes_off_and_on_is_not_published_again(self):
        with tempfile.TemporaryDirectory() as folder:
            manager = self.start(folder, online=True)
            self.save(manager)
            self.spoken_with(manager)
            for online in (True, False, True):
                self.turn(manager.ha, online)
                await manager.publish_layouts()
            self.assertEqual([entity for entity, _, _ in manager.ha.published], [SENSOR])

    async def test_a_screen_nobody_spoke_with_goes_by_its_own_yaml_or_waits(self):
        with tempfile.TemporaryDirectory() as folder:
            self.save(self.start(folder, online=True))
            manager = self.start(folder, online=False)
            await manager.publish_layouts()
            self.assertEqual(manager.ha.published, [])
            manager.firmware.create({'board': 'guition', 'name': 'office-1', 'friendly_name': 'Office 1',
                                     'wifi_ssid': 'ssid', 'wifi_password': 'password'})
            await manager.publish_layouts()
            self.assertEqual([entity for entity, _, _ in manager.ha.published], [SENSOR])


if __name__ == '__main__':
    unittest.main()
