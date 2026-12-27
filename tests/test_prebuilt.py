"""The prebuilt firmware of the recommended boards (docs/PREBUILT.md): the manifest GitHub makes (tools/prebuilt.py) and
the quick start that installs from it (screen_manager/app/prebuilt.py, firmware/jobs.py)."""
import argparse
import gzip
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import sys
import tempfile
import unittest
import unittest.mock
import urllib.error
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / 'screen_manager/app'), str(ROOT / 'tests')]
import passport  # noqa: E402
from test_passport import image  # noqa: E402

HAS_AIOHTTP = importlib.util.find_spec('aiohttp') is not None
if HAS_AIOHTTP:
    from aiohttp import web
    from aiohttp.test_utils import TestServer
    import core
    from firmware import Firmware
    from prebuilt import Prebuilt, Unavailable
    from test_firmware_download import fake_cli

_spec = importlib.util.spec_from_file_location('prebuilt_tool', ROOT / 'tools/prebuilt.py')
tool = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(tool)

BOARD = 'sensecapd1'
IMAGE = image()
PACKED = gzip.compress(IMAGE)
ENTRY = {'state': 'ready', 'file': f'dev-0123456789-{BOARD}.bin.gz', 'firmware': '0.81.0', 'size': len(IMAGE), 'packed': len(PACKED),
         'sha256': hashlib.sha256(IMAGE).hexdigest(), 'revisions': [0, 99], 'languages': ['en', 'nl'], 'plugins': []}
SCREEN = {'board': BOARD, 'name': 'kitchen', 'friendly_name': 'Kitchen', 'wifi_ssid': 'Home net', 'wifi_password': 'very-secret-wifi',
          'prebuilt': True}


class TheTool(unittest.TestCase):
    def manifest(self, folder, ref='dev', commit='a' * 40, **more):
        out = Path(folder) / 'out.json'
        tool.manifest(argparse.Namespace(**{'ref': ref, 'commit': commit, 'out': out, 'previous': None, 'built': None, 'building': False, **more}))
        return json.loads(out.read_text())

    def test_a_busy_server_is_asked_again(self):
        busy, fine = tool.urllib.error.HTTPError('u', 503, 'max_conn', {}, None), unittest.mock.MagicMock()
        fine.__enter__.return_value.read.return_value = b'{}'
        with patch.object(tool.time, 'sleep') as sleep, patch('builtins.print'):
            with patch.object(tool.urllib.request, 'urlopen', side_effect=[busy, busy, fine]):
                self.assertEqual(tool.fetch('u'), b'{}')
            self.assertEqual([call.args[0] for call in sleep.call_args_list], [10, 20])
            with patch.object(tool.urllib.request, 'urlopen', side_effect=[busy] * 5), self.assertRaises(OSError):
                tool.fetch('u')

    def test_every_version_of_a_recommended_screen_has_its_own(self):
        shapes, variants = tool.shapes(), tool.variants()
        for board, shape in shapes.items():
            if shape.get('board') == board and shape['catalog'].get('recommended'):
                self.assertIn(board, variants)
        for key, (board, _) in variants.items():
            self.assertIn(shapes[board]['chip'], tool.BOOTLOADERS)
            self.assertFalse(shapes[board].get('wide_slots'), 'no room for a passport')
        self.assertEqual({key: parts for key, (board, parts) in variants.items() if board == BOARD},
                         {BOARD: {'PANEL': 'GX'}, f'{BOARD}-dx': {'PANEL': 'DX'}})
        self.assertLessEqual({'jc8012p4a1', 'jc8012p4a1v2', 'jc8012p4a1v3'}, set(variants))
        self.assertNotIn('cyd', variants)

    def test_a_new_version_of_a_recommended_screen_joins_by_itself(self):
        import prebuilt_variants
        shapes = tool.shapes()
        shapes['waveshare101v2'] = {**shapes['waveshare101v3'], 'board': 'waveshare101v2',
                                    'catalog': {**shapes['waveshare101v3']['catalog'], 'recommended': False, 'choices': {'PANEL': ['A', 'B']}}}
        self.assertEqual(set(prebuilt_variants.variants(shapes)) - set(tool.variants()), {'waveshare101v2', 'waveshare101v2-b'})

    def test_the_app_asks_by_the_key_it_is_built_under(self):
        import prebuilt_variants
        shapes = tool.shapes()
        for key, (board, parts) in tool.variants().items():
            self.assertEqual(prebuilt_variants.key(board, shapes[board], parts), key)
        self.assertEqual(prebuilt_variants.key(BOARD, shapes[BOARD], {'PANEL': 'nonsense', 'OTHER': 'x'}), BOARD)

    def test_a_board_keeps_its_firmware_while_the_next_builds_and_when_that_fails(self):
        with tempfile.TemporaryDirectory() as folder:
            built = Path(folder) / 'built'
            built.mkdir()
            (built / f'{BOARD}.json').write_text(json.dumps({'sha256': 'one'}))
            first = self.manifest(folder, built=built)['boards']
            self.assertEqual((first[BOARD]['state'], first[BOARD]['file']), ('ready', f'dev-aaaaaaaaa-{BOARD}.bin.gz'))
            self.assertEqual({entry['state'] for board, entry in first.items() if board != BOARD}, {'failed'})
            before = Path(folder) / 'before.json'
            (Path(folder) / 'out.json').rename(before)
            during = self.manifest(folder, commit='b' * 40, previous=before, building=True)['boards'][BOARD]
            self.assertEqual((during['state'], during['file']), ('building', first[BOARD]['file']))
            after = self.manifest(folder, commit='b' * 40, previous=before, built=Path(folder) / 'nothing')['boards'][BOARD]
            self.assertEqual((after['state'], after['file']), ('failed', first[BOARD]['file']))
            other = self.manifest(folder, ref='screens-v1.0.0', previous=before, building=True)['boards'][BOARD]
            self.assertEqual(other, {'state': 'building'}, 'a release never takes the firmware of dev')

    def test_a_release_is_built_once_and_only_what_is_missing_again(self):
        tag, commit = 'screens-v9.9.9', 'a' * 40
        every = list(tool.variants())
        with tempfile.TemporaryDirectory() as folder:
            built, before = Path(folder) / 'built', Path(folder) / 'before.json'
            built.mkdir()
            for board in every[1:]:
                (built / f'{board}.json').write_text(json.dumps({'sha256': 'one'}))
            first = self.manifest(folder, ref=tag, built=built)
            before.write_text(json.dumps(first))
            self.assertEqual(tool.left(first, tag, commit), every[:1], 'the one that failed')
            again = self.manifest(folder, ref=tag, previous=before, building=True)['boards']
            self.assertEqual([again[board]['state'] for board in every], ['building'] + ['ready'] * (len(every) - 1))
            only = Path(folder) / 'only'
            only.mkdir()
            (only / f'{every[0]}.json').write_text(json.dumps({'sha256': 'two'}))
            done = self.manifest(folder, ref=tag, previous=before, built=only)
            self.assertEqual({entry['state'] for entry in done['boards'].values()}, {'ready'})
            self.assertEqual(tool.left(done, tag, commit), [], 'the tag has nothing to build')
            # Another commit under the same name: all of it again, and nothing of the old one is offered.
            self.assertEqual(tool.left(done, tag, 'b' * 40), every)
            before.write_text(json.dumps(done))
            moved = self.manifest(folder, ref=tag, commit='b' * 40, previous=before, building=True)['boards']
            self.assertEqual(set(map(json.dumps, moved.values())), {'{"state": "building"}'})
            self.assertEqual(tool.left({**done, 'ref': 'dev'}, 'dev', commit), every, 'on dev a run builds everything')

    def test_a_board_that_becomes_recommended_can_be_built(self):
        shapes = tool.shapes()
        for key, shape in shapes.items():
            if shape.get('board') == key and not shape.get('wide_slots'):
                with self.subTest(board=key):
                    picked = {**shapes, key: {**shape, 'catalog': {**shape['catalog'], 'recommended': True}}}
                    self.assertIn(key, tool.prebuilt_variants.boards(picked))
                    self.assertIn(shape['chip'], tool.BOOTLOADERS)

    def test_what_nothing_asks_for_any_more_goes(self):
        now, before = ({'ref': 'dev', 'boards': {BOARD: {'file': f'dev-{commit}-{BOARD}.bin.gz'}}} for commit in 'cb')
        names = ['dev.json', *(f'dev-{commit}-{BOARD}.bin.gz' for commit in 'abc'),
                 *(f'screens-v0.4.{n}{end}' for n in (9, 10, 11, 12) for end in ('.json', f'-a-{BOARD}.bin.gz'))]
        self.assertEqual(tool.stale(names, [now, before]), [f'dev-a-{BOARD}.bin.gz', 'screens-v0.4.9.json', f'screens-v0.4.9-a-{BOARD}.bin.gz'])

    def test_the_letters_a_prebuilt_firmware_lacks(self):
        self.assertNotIn('ru', tool.languages())
        self.assertIn('nl', tool.languages())

    def test_no_secret_of_a_person_can_be_in_it(self):
        for board, (_, parts) in tool.variants().items():
            with patch.object(tool, 'camera', return_value=('https://github.com/x/y', 'plugins/screen_camera', 'f' * 40, {'version': '1.0.0', 'parts': []})):
                text, _ = tool.profile(board, 'dev')
            self.assertNotIn('!secret', text)
            self.assertIn('passport: true', text)
            for name, value in parts.items():
                self.assertIn(f'  {name}: "{value}"\n', text)


@unittest.skipUnless(HAS_AIOHTTP, 'Run using .venv-portal/bin/python for server tests')
class TheApp(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        self.entry, self.packed, self.asked = dict(ENTRY), PACKED, []
        self.answer = {'format': 1, 'ref': 'dev', 'commit': 'c', 'at': 1, 'boards': {BOARD: self.entry}}

        async def file(request):
            self.asked.append(request.path)
            if request.path == '/dev.json' and self.answer:
                return web.json_response(self.answer)
            return web.Response(body=self.packed) if request.path.endswith('.bin.gz') else web.Response(status=404)
        app = web.Application()
        app.router.add_get('/{name}', file)
        self.server = TestServer(app)
        await self.server.start_server()
        self.addAsyncCleanup(self.server.close)
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.tmp = Path(folder.name)
        self.addCleanup(core.set_channel, core.channel())
        core.set_channel('dev')
        environment = patch.dict(os.environ, {**fake_cli(self.tmp), 'ESP_SCREENS_PREBUILT': str(self.server.make_url('')).rstrip('/')})
        environment.start()
        self.addCleanup(environment.stop)

    def firmware(self):
        return Firmware(self.tmp / 'esphome', self.tmp / 'data')

    async def test_what_new_screen_hears_of_a_board(self):
        async def state(board=BOARD, language='nl', **more):
            return (await Prebuilt().of(board, language, **more))['state']
        self.assertEqual(await state(), 'ready')
        self.assertEqual(await state(language='nl-BE'), 'ready')
        self.assertEqual(await state(language='ru'), 'language')
        self.assertEqual(await state(picked={'PANEL': 'GX'}), 'ready')
        self.assertEqual(await state(picked={'PANEL': 'DX'}), 'missing', 'never the firmware of the other panel')
        self.answer['boards'][f'{BOARD}-dx'] = dict(self.entry)
        self.assertEqual(await state(picked={'PANEL': 'DX'}), 'ready')
        self.assertEqual(await state(revision=100), 'revision')
        self.assertEqual(await state('cyd'), 'off')
        self.assertEqual(await state('guition'), 'missing')
        self.entry['state'] = 'building'
        self.assertEqual(await state(), 'ready', 'the one before serves until the new one is there')
        del self.entry['file']
        self.assertEqual(await state(), 'building')
        self.entry['state'] = 'failed'
        self.assertEqual(await state(), 'missing')
        self.answer['ref'] = 'screens-v0.0.1'
        self.assertEqual(await state(), 'missing', 'only what this app builds its own screens from')
        self.answer = None
        self.assertEqual(await state(), 'missing')
        core.set_channel(None)
        with patch.dict(os.environ):
            del os.environ['ESP_SCREENS_PREBUILT']
            self.assertEqual(await state(), 'off', 'a fork or a local copy builds its own')

    async def test_an_image_that_is_not_the_one_named_is_refused(self):
        self.packed = gzip.compress(IMAGE + b'x')
        with self.assertRaisesRegex(Unavailable, 'checksum'):
            await Prebuilt().image(BOARD, self.tmp / 'kept')
        self.packed = b'not gzip'
        with self.assertRaisesRegex(Unavailable, 'checksum'):
            await Prebuilt().image(BOARD, self.tmp / 'kept')
        self.packed = PACKED
        self.assertEqual(await Prebuilt().image(BOARD, self.tmp / 'kept'), IMAGE)
        self.asked.clear()
        self.assertEqual(await Prebuilt().image(BOARD, self.tmp / 'kept'), IMAGE)
        self.assertEqual(self.asked, ['/dev.json'], 'a second screen of this board downloads nothing')
        self.entry['file'] = '../../secrets.yaml'
        with self.assertRaises(Unavailable):
            await Prebuilt().image(BOARD, self.tmp / 'kept')

    async def test_the_quick_start_compiles_nothing_and_fills_the_passport(self):
        f = self.firmware()
        f.install({**SCREEN, 'target': 'download'})
        self.assertTrue(f.job['prebuilt'])
        await f.task
        log = '\n'.join(f.logs)
        self.assertEqual(f.job['state'], 'success', log)
        self.assertNotIn('ESPHome: compile', log)
        self.assertNotIn('very-secret-wifi', log)
        path, _ = f.image('kitchen.yaml')
        data = path.read_bytes()
        self.assertEqual(data[:0xC000] + data[0xD000:], IMAGE[:0xC000] + IMAGE[0xD000:])
        block = data[0xC000:0xD000]
        for part in (b'TESSPAS1', b'kitchen', b'Home net', b'very-secret-wifi'):
            self.assertIn(part, block)
        self.assertEqual(path.stat().st_mode & 0o777, 0o600)
        f.flashed('kitchen.yaml')
        self.assertFalse(path.exists(), 'the image with the keys goes once it is on the screen')
        self.assertFalse(f.takes_prebuilt({'file': 'kitchen.yaml', 'action': 'download'}), 'the next build is its own')

    async def test_the_panel_a_person_chose_decides_the_firmware(self):
        other = IMAGE[:-4] + b'DXDX'
        self.answer['boards'][f'{BOARD}-dx'] = {**ENTRY, 'file': f'dev-0123456789-{BOARD}-dx.bin.gz', 'sha256': hashlib.sha256(other).hexdigest()}
        self.packed = gzip.compress(other)
        f = self.firmware()
        f.install({**SCREEN, 'choices': {'PANEL': 'DX'}, 'target': 'download'})
        await f.task
        self.assertEqual(f.job['state'], 'success', list(f.logs))
        self.assertTrue(f.image('kitchen.yaml')[0].read_bytes().endswith(b'DXDX'))

    async def test_a_try_again_takes_it_again_until_a_person_builds_it(self):
        f = self.firmware()
        self.packed = b'broken'
        f.install({**SCREEN, 'target': 'download'})
        await f.task
        self.assertEqual(f.job['state'], 'failed')
        self.packed = PACKED
        f.start({'file': 'kitchen.yaml', 'action': 'download'})
        await f.task
        self.assertEqual((f.job['state'], f.job['prebuilt']), ('success', True))
        f.start({'file': 'kitchen.yaml', 'action': 'download', 'prebuilt': False})
        await f.task
        self.assertEqual((f.job['state'], f.job['prebuilt']), ('success', False), list(f.logs))
        self.assertIn('ESPHome: compile', f.logs)
        path, _ = f.image('kitchen.yaml')
        self.assertEqual(path.read_bytes(), b'\xe9factory-kitchen', 'and the page gets the build, not the prebuilt before it')

    async def test_an_override_needs_a_build_and_wi_fi_never_takes_it(self):
        f = self.firmware()
        f.install({**SCREEN, 'target': 'download'})
        await f.task
        self.assertFalse(f.takes_prebuilt({'file': 'kitchen.yaml', 'action': 'install', 'target': 'OTA', 'prebuilt': True}))
        f.save_override('kitchen.yaml', 'logger:\n  level: DEBUG\n')
        self.assertFalse(f.takes_prebuilt({'file': 'kitchen.yaml', 'action': 'download'}))


if __name__ == '__main__':
    unittest.main()
