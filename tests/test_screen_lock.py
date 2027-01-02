"""The lock of a screen in the app (docs/LOCK.md): what locks is kept per device and goes to the screen before its pages;
the code goes to the screen alone and can be read nowhere afterwards.

The screen's own rules are in tests/test_glass_lock.cpp, run here for the one thing both sides must agree on: the hash."""
import importlib.util
import io
import json
import logging
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'screen_manager/app'))
sys.path.insert(0, str(ROOT / 'tests'))
import screen_lock  # noqa: E402
from page_delivery import Sender  # noqa: E402
import test_page_delivery  # noqa: E402

HAS_AIOHTTP = importlib.util.find_spec('aiohttp') is not None
OFFICE, KITCHEN = '00000000000000aa', '00000000000000bb'


class Code(unittest.TestCase):
    def test_the_screen_makes_the_same_hash(self):
        source = (ROOT / 'tests/test_glass_lock.cpp').read_text()
        salt = bytes.fromhex(next(line for line in source.splitlines() if 'SALT_HEX' in line and '"' in line).split('"')[1])
        codes = ['0000', '1470', '9999']
        with tempfile.TemporaryDirectory() as folder:
            binary = Path(folder) / 'lock'
            subprocess.run(['clang++', '-std=c++17', '-I.', 'tests/test_glass_lock.cpp', '-o', str(binary)], cwd=ROOT, check=True)
            said = subprocess.run([str(binary), *codes], check=True, capture_output=True, text=True).stdout.split()
        self.assertEqual(said[:len(codes)], [screen_lock.sealed(code, salt)[1] for code in codes])

    def test_every_code_is_sealed_with_a_salt_of_its_own(self):
        first, second = screen_lock.sealed('1470'), screen_lock.sealed('1470')
        self.assertNotEqual(first, second)
        self.assertEqual([len(part) for part in first], [32, 64])
        self.assertNotIn('1470', repr(sorted(vars(screen_lock.ScreenLocks))))


class Store(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.path = Path(folder.name) / 'screen-locks.json'
        self.locks = screen_lock.ScreenLocks(self.path)

    def test_what_locks_is_kept_per_device_and_never_the_code(self):
        self.assertEqual(self.locks.get('d1'), {'code': False, 'screen': False, 'pages': []})
        self.locks.has_code('d1', True)
        self.locks.choose('d1', {'screen': True, 'pages': [OFFICE, OFFICE]})
        again = screen_lock.ScreenLocks(self.path)
        self.assertEqual(again.get('d1'), {'code': True, 'screen': True, 'pages': [OFFICE]})
        self.assertEqual(json.loads(self.path.read_text()),
                         {'version': 1, 'screens': {'d1': {'code': True, 'screen': True, 'pages': [OFFICE]}}})
        again.get('d1')['pages'].clear()
        self.assertEqual(again.get('d1')['pages'], [OFFICE], 'a copy, never the kept choice')
        again.forget('d1')
        self.assertEqual(json.loads(self.path.read_text())['screens'], {})

    def test_a_screen_that_lost_its_code_keeps_what_was_chosen(self):
        self.locks.has_code('d1', True)
        self.locks.choose('d1', {'screen': True, 'pages': [OFFICE]})
        self.locks.has_code('d1', False)
        self.assertEqual(self.locks.get('d1'), {'code': False, 'screen': True, 'pages': [OFFICE]})

    def test_what_is_no_lock_is_refused(self):
        for wrong in (None, {}, {'screen': 1, 'pages': []}, {'screen': True}, {'screen': True, 'pages': 'x'},
                      {'screen': True, 'pages': ['Office']}, {'screen': True, 'pages': [OFFICE.upper()]},
                      {'screen': True, 'pages': [], 'code': '1470'}, {'screen': True, 'pages': [f'{n:016x}' for n in range(65)]}):
            with self.subTest(wrong), self.assertRaises(ValueError):
                screen_lock.validate(wrong)

    def test_a_file_nobody_can_read_starts_over(self):
        self.path.write_text(json.dumps({'version': 1, 'screens': {'d1': {'screen': 'yes'}, 'd2': {'code': True, 'screen': True, 'pages': []}}}))
        with self.assertLogs('screen_manager', 'WARNING'):
            locks = screen_lock.ScreenLocks(self.path)
        self.assertEqual((locks.get('d1')['screen'], locks.get('d2')['screen']), (False, True))


class Delivery(unittest.IsolatedAsyncioTestCase):
    """The op `lock` beside a layout, on the delivery tests' own screen."""
    def setUp(self):
        test_page_delivery.DeliveryTests.setUp(self)
        self.lock, self.heard, self.features, self.code = {'code': True, 'screen': True, 'pages': [OFFICE]}, [], ['lock'], 1
        self.refuse = False
        screen = self.screen

        async def send(message):
            if message['op'] == 'lock':
                if self.refuse:
                    raise TimeoutError('no answer')
                screen.messages.append(dict(message))
                screen.sequence = message['seq']
                return {**screen.answer(message), 'status': 'Synced' if screen.active else 'Loading tiles'}
            answer = await screen.send(message)
            if message['op'] == 'hello':
                answer.update(features=self.features, lock_code=self.code)
            return answer
        self.sender = Sender(send)
        self.sender.lock_message = lambda: screen_lock.message(self.lock)
        self.sender.on_lock_code = self.heard.append

    sync = test_page_delivery.DeliveryTests.sync

    def ops(self):
        return [message['op'] for message in self.screen.messages]

    async def test_what_locks_goes_before_the_first_page(self):
        await self.sync()
        self.assertEqual(self.ops()[:3], ['hello', 'lock', 'begin'])
        told = self.screen.messages[1]
        self.assertEqual((told['on'], told['pages']), (1, [OFFICE]))
        self.assertEqual(self.heard, [True])

    async def test_a_screen_that_did_not_take_it_gets_no_pages(self):
        self.refuse = True
        with self.assertRaises(Exception):
            await self.sync()
        self.assertNotIn('begin', self.ops())
        self.assertNotIn('page', self.ops())

    async def test_a_change_goes_at_once_and_only_a_change(self):
        await self.sync()
        self.screen.messages.clear()
        await self.sender.lock_changed()
        self.assertEqual(self.ops(), [])
        self.lock = {**self.lock, 'screen': False, 'pages': [OFFICE, KITCHEN]}
        await self.sender.lock_changed()
        self.assertEqual([(m['on'], m['pages']) for m in self.screen.messages], [(0, [OFFICE, KITCHEN])])
        self.screen.messages.clear()
        await self.sync()
        self.assertEqual(self.ops(), [])

    async def test_a_screen_that_restarted_hears_it_again(self):
        await self.sync()
        self.sender.disconnected()
        self.screen.messages.clear()
        await self.sync()
        self.assertEqual(self.ops()[:2], ['hello', 'lock'])

    async def test_older_firmware_hears_nothing_of_it(self):
        self.features = []
        await self.sync()
        await self.sender.lock_changed()
        self.assertNotIn('lock', self.ops())
        self.assertEqual(self.heard, [])


@unittest.skipUnless(HAS_AIOHTTP, 'aiohttp is not installed')
class Work(unittest.IsolatedAsyncioTestCase):
    """The manager's part, with a screen that is there and the connection to it replaced."""
    def setUp(self):
        from manager.entries import Entries
        from manager.locks import Locks
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.sent = []

        class Home(Locks, Entries):  # the address and the key by the app's own way to them
            path = Path(folder.name) / 'layouts.json'
            aliases, page_senders, ha = {}, {}, mock.Mock()
            found = {'id': 'text.hall', 'device_id': 'd1', 'name': 'Hall', 'node': 'hall', 'ip': '192.0.2.7', 'online': True}
            notify = mock.Mock()
            firmware = mock.Mock(**{'profile_names.return_value': {'hall.yaml': {'node': 'hall', 'api_key': 'a-key'}}})

            def screen(self, inbox):
                return self.found if inbox == 'text.hall' else None

        self.home = Home()
        self.home.ha.devices = []
        self.home.boot_entries()
        self.home.boot_locks()

        async def send(host, key, salt, sealed):
            self.sent.append((host, key, salt, sealed))
            return bool(sealed)
        patch = mock.patch('manager.locks.send_code', send)
        patch.start()
        self.addCleanup(patch.stop)

    async def test_the_code_goes_to_the_screen_sealed_and_is_kept_nowhere(self):
        log = io.StringIO()
        handler = logging.StreamHandler(log)
        logging.getLogger('screen_manager').addHandler(handler)
        self.addCleanup(logging.getLogger('screen_manager').removeHandler, handler)
        answer = await self.home.set_lock_code('text.hall', '1470')
        self.assertEqual(answer, {'code': True, 'screen': False, 'pages': []}, 'nothing locks by itself')
        (host, key, salt, sealed), = self.sent
        self.assertEqual((host, key), ('192.0.2.7', 'a-key'))
        self.assertEqual(sealed, screen_lock.sealed('1470', bytes.fromhex(salt))[1])
        kept = self.home.locks.path.read_text()
        for text in (kept, log.getvalue(), json.dumps(answer)):
            for secret in ('1470', salt, sealed):
                self.assertNotIn(secret, text)
        self.home.ha.call.assert_not_called()  # never through Home Assistant

    async def test_nothing_locks_without_a_code(self):
        with self.assertRaises(ValueError):
            self.home.choose_lock('text.hall', {'screen': True, 'pages': []})
        await self.home.set_lock_code('text.hall', '1470')
        self.assertEqual(self.home.choose_lock('text.hall', {'screen': True, 'pages': [OFFICE]})['pages'], [OFFICE])
        # A new code leaves what locks; no code takes it away.
        self.assertEqual((await self.home.set_lock_code('text.hall', '2580'))['pages'], [OFFICE])
        self.assertEqual(await self.home.set_lock_code('text.hall', None), {'code': False, 'screen': False, 'pages': []})
        self.assertEqual(self.sent[-1][2:], ('', ''))

    async def test_only_four_digits_are_a_code(self):
        for wrong in ('', '147', '14700', '14a0', '١٢٣٤', 1470, ['1', '4', '7', '0']):
            with self.subTest(wrong), self.assertRaises(ValueError):
                await self.home.set_lock_code('text.hall', wrong)
        self.assertEqual(self.sent, [])

    async def test_a_screen_out_of_reach_changes_nothing(self):
        async def gone(*_):
            raise ConnectionError('1470')
        with mock.patch('manager.locks.send_code', gone), self.assertLogs('screen_manager', 'WARNING') as log:
            with self.assertRaises(ValueError) as refused:
                await self.home.set_lock_code('text.hall', '1470')
        self.assertNotIn('1470', str(refused.exception) + ''.join(log.output))
        self.assertFalse(self.home.locks.get('d1')['code'])
        self.home.found = {**self.home.found, 'online': False}
        with self.assertRaises(ValueError):
            await self.home.set_lock_code('text.hall', '1470')
        self.assertEqual(self.sent, [])

    async def test_a_screen_nobody_paired_has_no_lock(self):
        for work in (lambda: self.home.choose_lock('text.other', {'screen': False, 'pages': []}),):
            with self.assertRaises(ValueError):
                work()


if __name__ == '__main__':
    unittest.main()
