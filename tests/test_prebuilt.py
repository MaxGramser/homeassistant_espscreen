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
sys.path[:0] = [str(ROOT / 'screen_manager/app'), str(ROOT / 'tests'), str(ROOT / 'tools')]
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

def listed(plugin, needs, **manifest):
    return {'id': plugin, 'repo': 'https://github.com/x/y', 'path': f'plugins/{plugin}', 'release': {'sha': 'f' * 40}, 'status': 'ok',
            'manifest': {'id': plugin, 'version': '1.0.0', 'requires': {'features': needs}, 'boards': 'any', **manifest}}


# The plugins index as tools/prebuilt.py reads it, with what the boards' firmware takes of it.
INDEX = {entry['id']: entry for entry in (
    listed('screen_camera', ['camera_sensor'], provides=['camera'], parts=[
        {'id': 'video', 'file': 'parts/video.yaml', 'features': ['microphone'], 'default': True},
        {'id': 'extra', 'file': 'parts/extra.yaml', 'default': False}, {'id': 'far', 'file': 'parts/far.yaml', 'features': ['harp'], 'default': True}]),
    listed('voice_assist', ['microphone', 'speaker', 'media_player']), listed('tap_sound', ['speaker']))}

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
        for one in variants.values():
            self.assertIn(shapes[one.board]['chip'], tool.BOOTLOADERS)
            self.assertFalse(shapes[one.board].get('wide_slots'), 'no room for a passport')
        self.assertEqual({key: one.parts for key, one in variants.items() if one.board == BOARD},
                         {BOARD: {'PANEL': 'GX'}, f'{BOARD}-dx': {'PANEL': 'DX'}})
        self.assertLessEqual({'jc8012p4a1', 'jc8012p4a1v2', 'jc8012p4a1v3'}, set(variants))
        self.assertNotIn('cyd', variants)

    def test_a_new_version_of_a_recommended_screen_joins_by_itself(self):
        import prebuilt_variants
        shapes = tool.shapes()
        shapes['waveshare101v2'] = {**shapes['waveshare101v3'], 'board': 'waveshare101v2',
                                    'catalog': {**shapes['waveshare101v3']['catalog'], 'recommended': False, 'choices': {'PANEL': ['A', 'B']}}}
        self.assertEqual(set(prebuilt_variants.variants(shapes)) - set(tool.variants()), {'waveshare101v2', 'waveshare101v2-b', 'waveshare101v2-full', 'waveshare101v2-b-full'})

    def test_the_app_asks_by_the_key_it_is_built_under(self):
        import prebuilt_variants
        shapes = tool.shapes()
        for key, one in tool.variants().items():
            self.assertEqual(prebuilt_variants.key(one.board, shapes[one.board], one.parts, one.edition), key)
        self.assertEqual(prebuilt_variants.key(BOARD, shapes[BOARD], {'PANEL': 'nonsense', 'OTHER': 'x'}), BOARD)
        with self.assertRaises(KeyError, msg='never the standard firmware for another edition'):
            prebuilt_variants.key(BOARD, shapes[BOARD], None, 'nonsense')

    def test_a_board_names_its_editions(self):
        import prebuilt_variants
        shapes = tool.shapes()
        # What Max asked for: every recommended ESP32-P4 screen with a camera, a speaker and a microphone.
        full = {one.board: one.adds for one in tool.variants().values() if one.edition == 'full'}
        self.assertEqual(full, {board: ('voice_assist', 'tap_sound') for board in prebuilt_variants.boards(shapes)
                                if {'camera_sensor', 'speaker', 'microphone'} <= set(shapes[board]['features'])})
        # An edition of a board sold with other parts is made for each of them, under a name of its own.
        shapes[BOARD] = {**shapes[BOARD], 'catalog': {**shapes[BOARD]['catalog'], 'prebuilt': {'quiet': ['one'], 'loud': ['one', 'two']}}}
        self.assertEqual({key: one.adds for key, one in prebuilt_variants.variants(shapes).items() if one.board == BOARD}, {
            BOARD: (), f'{BOARD}-quiet': ('one',), f'{BOARD}-loud': ('one', 'two'),
            f'{BOARD}-dx': (), f'{BOARD}-dx-quiet': ('one',), f'{BOARD}-dx-loud': ('one', 'two')})

    def test_what_boards_yaml_may_say_of_an_edition(self):
        import generate_board_shapes as generator
        parts = {'PANEL': ['GX', 'DX']}
        self.assertEqual(generator.editions_of('b', {}, parts), {})
        self.assertEqual(generator.editions_of('b', {'prebuilt': {'full': ['tap_sound']}}, parts), {'full': ['tap_sound']})
        for wrong in ({'dx': ['tap_sound']}, {'Full': ['tap_sound']}, {'a-b': ['tap_sound']}, {'full': []}, {'full': 'tap_sound'},
                      {'full': ['tap_sound', 'tap_sound']}, {'full': ['../x']}, ['full'], 'full'):
            with self.subTest(wrong=wrong), self.assertRaises(SystemExit):
                generator.editions_of('b', {'prebuilt': wrong}, parts)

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
        for key, one in tool.variants().items():
            with patch.object(tool, 'offered', return_value=INDEX):
                text, _ = tool.profile(key, 'dev')
            self.assertNotIn('!secret', text)
            self.assertIn('passport: true', text)
            for name, value in one.parts.items():
                self.assertIn(f'  {name}: "{value}"\n', text)

    def test_what_is_in_a_firmware(self):
        with patch.object(tool, 'offered', return_value=INDEX) as asked:
            inside = {key: tool.profile(key, 'dev') for key in tool.variants()}
        self.assertEqual(asked.call_count, sum(bool(plugins) for _, plugins in inside.values()), 'the index is read only for a firmware with plugins')
        ids = {key: [plugin['id'] for plugin in plugins] for key, (_, plugins) in inside.items()}
        self.assertEqual((ids['guition'], ids['reterminald1001'], ids['reterminald1001-full']),
                         ([], ['screen_camera'], ['screen_camera', 'voice_assist', 'tap_sound']))
        text, plugins = inside['reterminald1001-full']
        self.assertEqual(plugins[0]['parts'], ['video'], 'the parts it proposes, on a board that has what they need')
        for name in ids['reterminald1001-full']:
            self.assertEqual(text.count(f'  plugin_{name}:\n'), 1)
            self.assertEqual(text.count(f'path: plugins/{name}/components\n'), 1)
        self.assertEqual((text.count('\npackages:\n'), text.count('\nexternal_components:\n')), (1, 1))

    def test_a_firmware_has_what_it_promises_or_is_not_built(self):
        def without(name): return {key: entry for key, entry in INDEX.items() if key != name}
        def changed(name, **manifest): return {**INDEX, name: {**INDEX[name], 'manifest': {**INDEX[name]['manifest'], **manifest}}}
        for index in (without('voice_assist'), without('screen_camera'), {**INDEX, 'tap_sound': {**INDEX['tap_sound'], 'status': 'gone'}},
                      changed('tap_sound', requires={'features': ['harp']}), changed('tap_sound', boards=['cyd'])):
            with patch.object(tool, 'offered', return_value=index), self.assertRaises(SystemExit):
                tool.profile('reterminald1001-full', 'dev')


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
        self.assertTrue(f.jobs['kitchen.yaml'].facts['prebuilt'])
        await f.jobs['kitchen.yaml'].task
        log = '\n'.join(f.jobs['kitchen.yaml'].logs)
        self.assertEqual(f.jobs['kitchen.yaml'].state, 'success', log)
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
        await f.jobs['kitchen.yaml'].task
        self.assertEqual(f.jobs['kitchen.yaml'].state, 'success', list(f.jobs['kitchen.yaml'].logs))
        self.assertTrue(f.image('kitchen.yaml')[0].read_bytes().endswith(b'DXDX'))

    async def test_another_edition_is_the_one_that_goes_on_also_at_a_try_again(self):
        board, full = 'reterminald1001', IMAGE[:-4] + b'FULL'
        self.answer['boards'] = {board: self.entry}
        ahead = Prebuilt()
        self.assertEqual((await ahead.of(board, 'nl', edition='full'))['state'], 'missing', 'a manifest from before this edition')
        self.answer['boards'][f'{board}-full'] = {'state': 'building'}
        self.assertEqual((await Prebuilt().of(board, 'nl', edition='full'))['state'], 'building')
        self.answer['boards'][f'{board}-full'] = {**ENTRY, 'file': f'dev-0123456789-{board}-full.bin.gz', 'sha256': hashlib.sha256(full).hexdigest(),
                                                  'plugins': [{'id': 'tap_sound'}]}
        ahead = Prebuilt()
        self.assertEqual((await ahead.of(board, 'nl', edition='full'))['plugins'], [{'id': 'tap_sound'}])
        self.assertEqual((await ahead.of(board, 'nl'))['plugins'], [], 'the standard one is as it was')
        for wrong in ('nonsense', ['full'], 1):
            self.assertEqual((await ahead.of(board, 'nl', edition=wrong))['state'], 'missing', wrong)
        f = self.firmware()
        self.packed = b'broken'
        f.install({**SCREEN, 'board': board, 'edition': 'full', 'target': 'download'})
        await f.jobs['kitchen.yaml'].task
        self.assertEqual(f.jobs['kitchen.yaml'].state, 'failed')
        self.packed = gzip.compress(full)
        f.start({'file': 'kitchen.yaml', 'action': 'download'})
        await f.jobs['kitchen.yaml'].task
        self.assertEqual(f.jobs['kitchen.yaml'].state, 'success', list(f.jobs['kitchen.yaml'].logs))
        self.assertTrue(f.image('kitchen.yaml')[0].read_bytes().endswith(b'FULL'))

    async def test_new_screen_offers_an_edition_and_puts_it_on_with_its_plugins(self):
        """The whole way: what the page asks, what it sends, the image it gets and the plugins file the next build takes."""
        from aiohttp.test_utils import TestClient
        from manager import Manager
        from plugins.known import Entry, read_folder
        from server import create_app
        from test_screen_owned_settings import fake_ha
        board, full = 'reterminald1001', IMAGE[:-4] + b'FULL'
        names = ['screen_camera', 'voice_assist', 'tap_sound']
        self.answer['boards'] = {board: self.entry, f'{board}-full': {
            **ENTRY, 'file': f'dev-0123456789-{board}-full.bin.gz', 'sha256': hashlib.sha256(full).hexdigest(),
            'plugins': [{'id': name, 'version': '1.0.0', 'ref': 'b' * 40, 'parts': []} for name in names]}}
        self.packed = gzip.compress(full)
        seen = read_folder(ROOT / 'tests/fixtures/plugins/clock_words').snapshot()
        index = {name: Entry(**{**seen, 'raw': {**seen['raw'], 'id': name}, 'source': 'index', 'label': 'tessera', 'ref': 'a' * 40,
                                'repo': 'https://github.com/x/y', 'path': f'plugins/{name}'}) for name in names}
        with patch.dict(os.environ, {'ESPHOME_CONFIG': str(self.tmp / 'esphome')}), patch.object(core, 'plugins_enabled', lambda: True):
            m = Manager(fake_ha(), self.tmp / 'screens.json')
            m.plugins.index, m.plugins.ready = index, True
            async with TestClient(TestServer(create_app(m, True))) as client:
                headers = {'X-Screen-CSRF': (await (await client.get('/api/inventory')).json())['csrf']}

                async def offers(of=board):
                    answer = await (await client.get(f'/api/boards/{of}/prebuilt')).json()
                    return answer['state'], [(one['id'], one['state'], [plugin['id'] for plugin in one['adds']]) for one in answer['editions']]
                self.assertEqual(await offers(), ('ready', [('full', 'ready', ['voice_assist', 'tap_sound'])]))
                self.assertEqual(await offers('cyd'), ('off', []))
                self.assertEqual(await offers('nonsense'), ('off', []))
                sent = {**SCREEN, 'board': board, 'edition': 'full', 'target': 'download'}
                # A plugin this app cannot keep on the screen: the edition is not offered, and refused before a file is made.
                gone = index.pop('tap_sound')
                self.assertEqual(await offers(), ('ready', []))
                self.assertEqual((await client.post('/api/firmware/profiles', headers=headers, json=sent)).status, 400)
                index['tap_sound'] = gone
                self.assertEqual((await client.post('/api/firmware/profiles', headers=headers, json={**sent, 'edition': 'nonsense'})).status, 400)
                self.assertFalse((self.tmp / 'esphome/kitchen.yaml').exists())
                made = await client.post('/api/firmware/profiles', headers=headers, json=sent)
                self.assertEqual(made.status, 200, await made.text())
                await m.build_queue.idle()
                image = await (await client.get('/api/firmware/profiles/kitchen.yaml/download')).read()
                self.assertTrue(image.endswith(b'FULL'))
                text = (self.tmp / 'esphome/kitchen.plugins.yaml').read_text()
                for name in names:
                    self.assertIn(f'ref: {"b" * 40}  # {name} 1.0.0', text)

    async def test_a_try_again_takes_it_again_until_a_person_builds_it(self):
        f = self.firmware()
        self.packed = b'broken'
        f.install({**SCREEN, 'target': 'download'})
        await f.jobs['kitchen.yaml'].task
        self.assertEqual(f.jobs['kitchen.yaml'].state, 'failed')
        self.packed = PACKED
        f.start({'file': 'kitchen.yaml', 'action': 'download'})
        await f.jobs['kitchen.yaml'].task
        self.assertEqual((f.jobs['kitchen.yaml'].state, f.jobs['kitchen.yaml'].facts['prebuilt']), ('success', True))
        f.start({'file': 'kitchen.yaml', 'action': 'download', 'prebuilt': False})
        await f.jobs['kitchen.yaml'].task
        self.assertEqual((f.jobs['kitchen.yaml'].state, f.jobs['kitchen.yaml'].facts['prebuilt']), ('success', False), list(f.jobs['kitchen.yaml'].logs))
        self.assertIn('ESPHome: compile', f.jobs['kitchen.yaml'].logs)
        path, _ = f.image('kitchen.yaml')
        self.assertEqual(path.read_bytes(), b'\xe9factory-kitchen', 'and the page gets the build, not the prebuilt before it')

    async def test_an_override_needs_a_build_and_wi_fi_never_takes_it(self):
        f = self.firmware()
        f.install({**SCREEN, 'target': 'download'})
        await f.jobs['kitchen.yaml'].task
        self.assertFalse(f.takes_prebuilt({'file': 'kitchen.yaml', 'action': 'install', 'target': 'OTA', 'prebuilt': True}))
        f.save_override('kitchen.yaml', 'logger:\n  level: DEBUG\n')
        self.assertFalse(f.takes_prebuilt({'file': 'kitchen.yaml', 'action': 'download'}))


if __name__ == '__main__':
    unittest.main()
