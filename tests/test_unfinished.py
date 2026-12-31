"""A screen New screen began and did not finish: how far its firmware came is kept over a restart, so the wizard can go on
with it or start it over, and says first what that costs (firmware/reached.py, web/src/model/unfinished.ts)."""
import importlib.util
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'screen_manager/app'))
from core import hotspot_name  # noqa: E402
from firmware import Firmware  # noqa: E402
from firmware.reached import Reached  # noqa: E402
from test_firmware_download import PROFILE, fake_cli  # noqa: E402

HAS_AIOHTTP = importlib.util.find_spec('aiohttp') is not None
if HAS_AIOHTTP:
    from aiohttp.test_utils import TestClient, TestServer
    from manager import Manager
    from server import create_app
    from test_screen_owned_settings import fake_ha

ATTIC = {**PROFILE, 'name': 'tessera-attic', 'friendly_name': 'Tessera attic'}
FILE = 'tessera-attic.yaml'


def firmware(tmp):
    return Firmware(Path(tmp) / 'esphome', Path(tmp) / 'data')


class HowFar(unittest.IsolatedAsyncioTestCase):
    async def test_each_step_outlives_a_restart(self):
        with tempfile.TemporaryDirectory() as tmp, patch.dict(os.environ, fake_cli(tmp)):
            f = firmware(tmp)
            f.install({**ATTIC, 'target': 'download'})
            await f.task
            self.assertEqual(firmware(tmp).reached.of(FILE), 'made', 'built, and still only in the app')
            f.image(FILE)
            self.assertEqual(firmware(tmp).downloaded, {FILE})
            f.flashed(FILE)
            again = firmware(tmp)
            self.assertEqual((again.installed, again.downloaded), ({FILE}, set()))

    async def test_a_build_that_failed_left_nothing_on_the_screen(self):
        with tempfile.TemporaryDirectory() as tmp, patch.dict(os.environ, {**fake_cli(tmp), 'ESPHOME_FAKE_EXIT': '1'}):
            f = firmware(tmp)
            f.install({**ATTIC, 'target': 'download'})
            await f.task
            self.assertEqual((f.job['state'], firmware(tmp).reached.of(FILE)), ('failed', 'made'))

    async def test_a_usb_write_that_broke_off_may_have_left_it_there(self):
        with tempfile.TemporaryDirectory() as tmp, patch.dict(os.environ, fake_cli(tmp)):
            f = firmware(tmp)
            f.create(ATTIC)
            with patch.object(Firmware, 'ports', return_value=['/dev/ttyUSB0']):
                run = Firmware.command

                async def command(self, profile, stage, *rest):
                    if stage == 'upload':
                        raise RuntimeError('the cable was pulled')
                    await run(self, profile, stage, *rest)
                with patch.object(Firmware, 'command', command):
                    f.start({'file': FILE, 'action': 'install', 'target': '/dev/ttyUSB0'})
                    await f.task
                self.assertEqual((f.job['state'], firmware(tmp).reached.of(FILE)), ('failed', 'tried'))
                f.start({'file': FILE, 'action': 'install', 'target': '/dev/ttyUSB0'})
                await f.task
            self.assertEqual((f.job['state'], firmware(tmp).reached.of(FILE)), ('success', 'installed'), list(f.logs))

    async def test_it_never_goes_back_and_a_new_profile_of_the_name_starts_anew(self):
        with tempfile.TemporaryDirectory() as tmp:
            f = firmware(tmp)
            f.create(ATTIC)
            f.reached.came(FILE, 'installed')
            f.reached.came(FILE, 'downloaded')
            self.assertEqual(f.reached.of(FILE), 'installed')
            await f.delete_profile(FILE)
            self.assertIsNone(firmware(tmp).reached.of(FILE))
            f.create(ATTIC)
            self.assertEqual(f.reached.of(FILE), 'made')

    def test_a_profile_from_before_or_a_broken_file_is_not_known(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'kept.json'
            for text in (None, 'not json', '{"version": 1, "profiles": []}', '{"version": 1, "profiles": {"a.yaml": "flying"}}'):
                if text is not None:
                    path.write_text(text)
                self.assertIsNone(Reached(path, lambda file: True).of('a.yaml'), text)

    def test_a_profile_deleted_outside_the_app_is_forgotten(self):
        with tempfile.TemporaryDirectory() as tmp:
            there = {'a.yaml', 'b.yaml'}
            kept = Reached(Path(tmp) / 'kept.json', there.__contains__)
            kept.made('a.yaml')
            there.remove('a.yaml')
            kept.made('b.yaml')
            self.assertEqual(Reached(kept.path, there.__contains__).steps, {'b.yaml': 'made'})

    def test_a_disk_that_refuses_does_not_stop_a_screen(self):
        with tempfile.TemporaryDirectory() as tmp:
            f = firmware(tmp)
            with patch('atomic.write_json', side_effect=OSError('full')), self.assertLogs('screen_manager', 'WARNING'):
                f.create(ATTIC)
            self.assertEqual(f.reached.of(FILE), 'made')


class Hotspot(unittest.TestCase):
    def test_tessera_is_said_once(self):
        for friendly, name in (('Attic', 'Tessera Attic'), ('Tessera attic', 'Tessera attic'), ('  tessera   attic ', 'tessera attic'),
                               ('TESSERA', 'TESSERA'), ('Tesseract', 'Tessera Tesseract'),
                               ('Tessera on the wall of the big attic', 'Tessera on the wall of the big')):
            with self.subTest(friendly):
                self.assertEqual(hotspot_name(friendly), name)


@unittest.skipUnless(HAS_AIOHTTP, 'Run using .venv-portal/bin/python for server tests')
class StartOver(unittest.IsolatedAsyncioTestCase):
    async def test_the_same_name_works_after_a_failed_build(self):
        with tempfile.TemporaryDirectory() as tmp, patch.dict(os.environ, {**fake_cli(tmp), 'ESPHOME_FAKE_EXIT': '1',
                                                                           'ESPHOME_CONFIG': str(Path(tmp) / 'esphome')}):
            m = Manager(fake_ha(), Path(tmp) / 'screens.json')
            async with TestClient(TestServer(create_app(m, True))) as client:
                headers = {'X-Screen-CSRF': (await (await client.get('/api/inventory')).json())['csrf']}

                async def make():
                    return await client.post('/api/firmware/profiles', headers=headers, json={**ATTIC, 'target': 'download'})

                async def light():
                    return await (await client.get('/api/inventory?light=1')).json()
                self.assertEqual((await make()).status, 200)
                await m.build_queue.idle()
                before = await light()
                self.assertEqual([(p['file'], p['reached'], p['override']) for p in before['pending']], [(FILE, 'made', False)])
                self.assertEqual([b['state'] for b in before['line']], ['failed'])
                self.assertEqual((await make()).status, 400, 'its name is its own until it is started over')
                m.firmware.save_override(FILE, 'logger:\n  level: DEBUG\n')
                self.assertTrue((await light())['pending'][0]['override'])
                gone = await client.delete(f'/api/firmware/profiles/{FILE}', headers=headers)
                self.assertEqual(gone.status, 200)
                after = await light()
                self.assertEqual((after['pending'], after['line']), ([], []), 'the failed build is not the next one\'s')
                self.assertEqual((await make()).status, 200)
                await m.build_queue.idle()


if __name__ == '__main__':
    unittest.main()
