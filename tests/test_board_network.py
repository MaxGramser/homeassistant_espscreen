"""The per-screen transport composes with existing profiles and their OTA queue."""

from pathlib import Path
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import AsyncMock, Mock, patch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'screen_manager/app'))

from board_network import ethernet_definition, with_ethernet
from firmware import Firmware
from updates import Updater


class NetworkProfileTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        if sys.platform == 'win32':
            # The add-on runs on Linux; Windows cannot fsync a directory through os.open.
            self.enterContext(patch('firmware.atomic.sync'))
        self.root = Path(temporary.name)
        self.firmware = Firmware(temporary.name, temporary.name)
        (self.root / 'secrets.yaml').write_text('wifi_ssid: test-network\nwifi_password: synthetic-password\n')

    def create(self, board='jc1060p470v2'):
        self.firmware.create({'board': board, 'name': 'test-panel', 'friendly_name': 'Test panel'})
        return self.root / 'test-panel.yaml'

    def test_enable_and_disable_preserve_bookkeeping_and_plugins(self):
        profile = self.create()
        self.firmware._ensure_include(profile, 'tessera_plugins', 'test-panel.plugins.yaml')
        original = profile.read_text()
        self.assertFalse(self.firmware.profile_names()[profile.name]['ethernet'])

        before, wired = self.firmware.set_board_ethernet(profile.name, True)
        self.assertEqual(before, original)
        self.assertEqual(profile.read_text(), wired)
        self.assertIn('tessera_plugins: !include test-panel.plugins.yaml', wired)
        self.assertIn('local_overrides: !include test-panel.local.yaml', wired)
        self.assertIn('id: !remove board_button', wired)
        self.assertTrue(self.firmware.profile_names()[profile.name]['ethernet'])
        self.assertEqual(self.firmware.set_board_ethernet(profile.name, True), (wired, wired))
        self.firmware.set_board_ethernet(profile.name, False)
        self.assertEqual(profile.read_text(), original)

    def test_declines_other_boards(self):
        profile = self.create('jc1060p470')
        self.assertNotIn('ethernet', self.firmware.profile_names()[profile.name])
        with self.assertRaises(ValueError):
            self.firmware.set_board_ethernet(profile.name, True)

    def test_declines_transport_in_the_existing_override(self):
        profile = self.create()
        (self.root / 'test-panel.local.yaml').write_text('packages: {other: !include ethernet.yaml}\n')
        before = profile.read_text()
        with self.assertRaises(ValueError):
            self.firmware.set_board_ethernet(profile.name, True)
        self.assertEqual(profile.read_text(), before)

    def test_declines_root_network_configuration(self):
        profile = self.create()
        profile.write_text(profile.read_text() + '\nnetwork: {}\n')
        with self.assertRaises(ValueError):
            self.firmware.set_board_ethernet(profile.name, True)

    def test_another_board_needs_only_its_ethernet_definition(self):
        definition = self.root / 'other_board.yaml'
        definition.write_text('ethernet:\n  type: W5500\n  cs_pin: GPIO10\n')
        profile = 'packages:\n  display: !include display.yaml\n'
        with patch('board_network.DEFINITIONS', self.root):
            self.assertIsNone(ethernet_definition('packages/unlisted.yaml'))
            wired = with_ethernet(profile, True, ethernet_definition('packages/other_board.yaml'))
        self.assertIn('type: W5500', wired)
        self.assertIn('priority: [ethernet, wifi]', wired)
        self.assertNotIn('board_button', wired)


class TransportUpdateTests(unittest.IsolatedAsyncioTestCase):
    def setUp(self):
        self.updater = object.__new__(Updater)
        self.updater.current_id = lambda inbox: inbox
        self.updater.screen = lambda inbox: {'online': True, 'ip': '192.0.2.1'}
        self.updater.resolve = lambda screen: ('test-panel.yaml', '192.0.2.1')
        self.firmware = Mock()
        self.firmware.set_board_ethernet.return_value = ('wifi', 'ethernet')
        self.updater.manager = SimpleNamespace(firmware=self.firmware)
        self.updater.results = {'text.test_panel': {'state': 'failed'}}
        self.updater.save = Mock()
        self.build = SimpleNamespace(screen='text.test_panel', file='test-panel.yaml', installed=False)

    async def test_restores_profile_when_upload_fails(self):
        self.updater.update_one = AsyncMock(return_value='failed')
        self.assertEqual(await self.updater.change_transport(self.build, True), 'failed')
        self.firmware.restore_board_profile.assert_called_once_with('test-panel.yaml', 'wifi', 'ethernet')

    async def test_keeps_profile_once_ota_accepted_it(self):
        async def rediscovery_timed_out(*args, **kwargs):
            self.build.installed = True
            return 'failed'

        self.updater.update_one = rediscovery_timed_out
        self.assertEqual(await self.updater.change_transport(self.build, True), 'failed')
        self.firmware.restore_board_profile.assert_not_called()

    async def test_waits_for_evidence_of_restart_on_the_same_firmware_version(self):
        def status(online, address):
            return {'online': online, 'ip': address, 'firmware': '0.68.0'}

        self.updater.verify_timeout = 1
        self.updater.poll_seconds = 0
        self.updater.speaks_region = lambda screen: True
        self.updater.screen = Mock(side_effect=[status(True, '192.0.2.1'), status(False, None),
                                                status(True, '192.0.2.2')])
        self.assertTrue(await self.updater.wait_for_target('text.test_panel', '0.68.0',
                                                           previous_address='192.0.2.1'))
        self.assertEqual(self.updater.screen.call_count, 3)


if __name__ == '__main__':
    unittest.main()
