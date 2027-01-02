"""The address and the API key only Home Assistant knows of a screen (esphome_entries.py), asked of it and never read
from its .storage."""
import asyncio
import sys
import types
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
APP = ROOT / 'screen_manager' / 'app'
sys.path.insert(0, str(APP))

import esphome_entries  # noqa: E402
from home_assistant.answers import Refused  # noqa: E402
from manager.entries import Entries  # noqa: E402


def diagnostics(host):
    return {'home_assistant': {}, 'data': {'config': {'data': {'host': host, 'noise_psk': '**REDACTED**'}}}}


class HA:
    """Home Assistant with its ESPHome integrations; `asked` is what was read of them."""
    online, registry, connection = True, [1], 1

    def __init__(self):
        self.entries = {'e1': {'state': 'loaded', 'modified_at': 1.0}, 'e2': {'state': 'loaded', 'modified_at': 1.0}}
        self.hosts = {'e1': '10.0.0.5', 'e2': 'kitchen.local'}
        self.keys = {'e1': 'KEY1', 'e2': 'KEY2'}
        self.devices = [{'id': 'd1', 'config_entries': ['e1']}, {'id': 'd2', 'config_entries': ['mqtt', 'e2']}]
        self.asked, self.fault = [], None

    async def esphome_entries(self):
        return self.entries

    async def entry_diagnostics(self, entry_id):
        self.asked.append(('host', entry_id))
        if self.fault:
            raise self.fault
        return diagnostics(self.hosts[entry_id])

    async def request(self, kind, **data):
        assert kind == 'esphome/get_encryption_key'
        self.asked.append(('key', data['entry_id']))
        if self.fault:
            raise self.fault
        return {'encryption_key': self.keys[data['entry_id']]}


class LookTests(unittest.IsolatedAsyncioTestCase):
    def setUp(self):
        self.ha, self.entries = HA(), esphome_entries.EsphomeEntries()

    async def look(self, **wanted):
        self.ha.asked.clear()
        return await self.entries.look(self.ha, wanted or {'mqtt': ['host', 'key'], 'e2': ['host', 'key']})

    def found(self):
        device = self.ha.devices[1]
        return self.entries.of(device, 'host'), self.entries.of(device, 'key')

    async def test_reads_what_is_wanted_once(self):
        self.assertEqual(self.found(), (None, None))
        self.assertTrue(await self.look())
        self.assertEqual(self.found(), ('kitchen.local', 'KEY2'))
        self.assertEqual(self.ha.asked, [('host', 'e2'), ('key', 'e2')], 'another integration is passed over')
        self.assertFalse(await self.look())
        self.assertEqual(self.ha.asked, [])
        self.assertIsNone(self.entries.of(self.ha.devices[0], 'host'), 'nobody wanted it')

    async def test_reads_again_after_a_change_and_on_a_new_connection(self):
        await self.look()
        self.ha.hosts['e2'], self.ha.entries['e2']['modified_at'] = '10.0.0.8', 2.0
        self.assertTrue(await self.look())
        self.assertEqual(self.found()[0], '10.0.0.8')
        self.ha.connection = 2
        self.assertFalse(await self.look(), 'the same again is no change')
        self.assertEqual(len(self.ha.asked), 2)

    async def test_keeps_what_it_knew_while_home_assistant_does_not_answer(self):
        await self.look()
        self.ha.connection, self.ha.fault = 2, TimeoutError()
        self.assertFalse(await self.look())
        self.assertEqual(self.found(), ('kitchen.local', 'KEY2'))
        self.ha.fault = None
        await self.look()
        self.assertEqual(len(self.ha.asked), 2, 'tried again the next round')

    async def test_an_older_home_assistant_refuses_the_key_once(self):
        self.ha.fault = Refused('Unknown command.', 'unknown_command')
        with self.assertLogs('screen_manager', 'INFO') as log:
            self.assertFalse(await self.look(e2=['key']))
        self.assertNotIn('KEY2', ''.join(log.output))
        self.assertEqual(self.found(), (None, None))
        await self.look(e2=['key'])
        self.assertEqual(self.ha.asked, [], 'not every half minute')
        self.entries.refused = {which: (stamp, 0) for which, (stamp, _) in self.entries.refused.items()}
        self.ha.fault = None
        self.assertTrue(await self.look(e2=['key']), 'but again after a while')

    async def test_an_entry_that_is_not_loaded_waits_and_one_that_went_is_forgotten(self):
        self.ha.entries['e2']['state'] = 'setup_retry'
        self.assertFalse(await self.look())
        self.assertEqual(self.ha.asked, [])
        self.ha.entries['e2']['state'] = 'loaded'
        await self.look()
        del self.ha.entries['e2']
        await self.look()
        self.assertEqual(self.found(), (None, None))

    async def test_a_disabled_integration_holds_up_no_other_and_comes_back_by_itself(self):
        """Disabling an entry unloads it and leaves its modified_at as it was."""
        wanted = {'e1': ['host', 'key'], 'e2': ['host', 'key']}
        first, second = self.ha.devices
        self.ha.entries['e1'].update(state='not_loaded', disabled_by='user')
        self.assertTrue(await self.look(**wanted))
        self.assertIsNone(self.entries.of(first, 'host'))
        self.assertEqual(self.found(), ('kitchen.local', 'KEY2'))
        # On again, with a refusal while Home Assistant was still loading it.
        self.ha.entries['e1'].update(state='loaded', disabled_by=None)
        self.ha.fault = Refused(code='500')
        await self.look(**wanted)
        self.assertIsNone(self.entries.of(first, 'host'))
        self.ha.fault, self.ha.entries['e1']['state'] = None, 'setup_in_progress'
        await self.look(**wanted)
        self.ha.entries['e1']['state'] = 'loaded'
        self.assertTrue(await self.look(**wanted))
        self.assertEqual((self.entries.of(first, 'host'), self.entries.of(first, 'key')), ('10.0.0.5', 'KEY1'))
        # Off once more: what was known stays, for it and for the other.
        self.ha.entries['e1']['state'] = 'not_loaded'
        self.assertFalse(await self.look(**wanted))
        self.assertEqual((self.entries.of(first, 'host'), self.found()[0]), ('10.0.0.5', 'kitchen.local'))

    async def test_no_log_line_has_the_key(self):
        with self.assertLogs('screen_manager', 'DEBUG') as log:
            esphome_entries.LOG.debug('start')
            await self.look()
            for fault in (Refused('KEY2', 'unknown_error'), ValueError('KEY2'), TimeoutError('KEY2')):
                self.ha.connection, self.ha.fault = self.ha.connection + 1, fault
                await self.look()
        self.assertGreater(len(log.output), 3)
        self.assertNotIn('KEY2', ''.join(log.output) + repr(self.entries))

    def test_only_a_host_that_reads_as_an_address(self):
        self.assertEqual(esphome_entries.host_in(diagnostics(' fd00::1 ')), 'fd00::1')
        for wrong in (diagnostics('bad host!'), diagnostics(None), {'data': {'config': None}}, {}, None, []):
            self.assertIsNone(esphome_entries.host_in(wrong))


class Manager(Entries):
    """A screen with its address and its YAML here, and one with neither."""
    def __init__(self):
        self.ha, self.told = HA(), 0
        self.firmware = types.SimpleNamespace(profile_names=lambda: {'one.yaml': {'node': 'one', 'api_key': 'YAML'}})
        self.list = [{'id': 's1', 'node': 'one', 'device_id': 'd1', 'ip': '10.0.0.5'}, {'id': 's2', 'node': 'two', 'device_id': 'd2', 'ip': None}]
        self.boot_entries()

    def screens(self):
        return self.list

    def notify(self):
        self.told += 1


class ManagerTests(unittest.IsolatedAsyncioTestCase):
    async def rounds(self, manager):
        pauses, real = [], asyncio.sleep

        async def sleep(seconds):
            pauses.append(seconds)
            if len(pauses) > 2:
                raise asyncio.CancelledError
            await real(0)
        fake = types.SimpleNamespace(sleep=sleep)
        import manager.entries as module
        module.asyncio, before = fake, module.asyncio
        try:
            with self.assertRaises(asyncio.CancelledError):
                await manager.entries_loop()
        finally:
            module.asyncio = before
        return pauses

    async def test_asks_only_for_the_screen_that_lacks_something(self):
        m = Manager()
        self.assertEqual(await self.rounds(m), [1, 30, 30])
        self.assertEqual(m.ha.asked, [('host', 'e2'), ('key', 'e2')])
        self.assertEqual(m.told, 1)
        one, two = m.list
        self.assertEqual((m.screen_key(one), m.entry_host(one)), ('YAML', None))
        self.assertEqual((m.screen_key(two), m.entry_host(two)), ('KEY2', 'kitchen.local'))
        self.assertEqual((m.screen_key(None), m.entry_host(None)), (None, None))

    async def test_a_home_whose_screens_say_it_all_is_never_asked(self):
        m = Manager()
        m.list.pop()
        m.ha.esphome_entries = None   # calling it would fail the round
        with self.assertNoLogs('screen_manager', 'ERROR'):
            await self.rounds(m)
        self.assertEqual(m.ha.asked, [])

    async def test_waits_for_home_assistant(self):
        m = Manager()
        m.ha.online = False
        self.assertEqual(await self.rounds(m), [1, 1, 1])


class SourceTests(unittest.TestCase):
    def test_the_key_goes_to_a_calls_camera_to_the_lock_and_to_what_a_report_takes_out(self):
        """Nobody else asks for it: no answer to the editor, no tool of the MCP server. The lock's code goes to the screen
        over the app's own encrypted connection (docs/LOCK.md)."""
        users = {str(path.relative_to(APP)) for path in APP.rglob('*.py') if 'screen_key(' in path.read_text(encoding='utf-8')}
        self.assertEqual(users, {'manager/entries.py', 'manager/calls.py', 'manager/locks.py', 'reports/collection.py'})

    def test_the_app_never_reads_home_assistants_own_storage(self):
        """`.storage` is Home Assistant's own and may change with any version: ask Home Assistant instead."""
        for path in APP.rglob('*.py'):
            with self.subTest(path=path.relative_to(APP)):
                self.assertNotRegex(path.read_text(encoding='utf-8'), r'\.storage/|core\.config_entries')


if __name__ == '__main__':
    unittest.main()
