"""Drawing a plugin on the app's own machine (screen_manager/app/plugins/drawing.py, docs/EMULATOR_ARCHITECTURE.md
"Drawing a plugin on this machine"): it waits in the build line, is made once of the very files the plugin has, says in
plain words why it did not come, and leaves nothing behind.

The compiler here is a script that writes a module by hand; .github/workflows/draw-tools.yml builds a real one with the
real tools, and web/wasm/test_plugin_module.mjs loads a real one into the preview."""
import asyncio
import io
import json
import os
from pathlib import Path
import sys
import tarfile
import tempfile
import unittest
from unittest import mock

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'screen_manager' / 'app'))

import draw_tools  # noqa: E402
import pinned_tool  # noqa: E402
import plugins as plugin_service  # noqa: E402
from plugins import drawing  # noqa: E402
from tests.test_build_queue import Owner, one_step  # noqa: E402
from tests.test_plugin_module import ABI, ENGLISH, Github, manifest, module  # noqa: E402

COMPILER = '''import os, sys, time
from pathlib import Path
said = Path(sys.argv[1], 'components/bus/bus.cpp').read_text()
print('[1/2] bus.cpp', flush=True)
Path(os.environ['HOME'], 'left').write_text('over')
if 'hang' in said: time.sleep(60)
if 'broken' in said: print('bus.cpp:1: error: no'); raise SystemExit(1)
if 'unfit' in said: raise SystemExit(2)
if 'killed' in said: print("em++: error: 'clang++ -c bus.cpp' failed (received SIGKILL (-9))"); raise SystemExit(1)
if 'secret' in said: print([name for name in os.environ if 'TOKEN' in name])
print('[2/2] bus.wasm', flush=True)
Path(sys.argv[3]).write_bytes(Path(__file__).with_name('made.wasm').read_bytes())
'''


class Tools:
    """The drawing tools, or Node, on the disk or not."""
    NAME = 'tools'

    def __init__(self, there=True, why='', error=None):
        self.build, self.ready, self.why, self.error = ('here',), there, why, error
        self.task = self.failed_at = None
        self.fetched = 0

    def there(self):
        return self.ready

    def path(self):
        return 'node' if self.ready else None

    def percent(self):
        return 50

    def want(self):
        self.fetched += 1

        async def fetch():
            self.ready = not self.why
        self.task = asyncio.get_running_loop().create_task(fetch())
        return ''

    def environment(self, node, work):
        return {'PATH': os.environ['PATH'], 'HOME': str(work), 'TMPDIR': str(work)}


class Drawn(unittest.IsolatedAsyncioTestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        kit = self.root / 'kit'
        (kit / 'web/wasm').mkdir(parents=True)
        (kit / 'web/wasm/build_plugin.py').write_text(COMPILER)
        (kit / 'web/wasm/made.wasm').write_bytes(module())
        work = self.root / 'work'
        work.mkdir()
        for patch in (mock.patch.object(drawing, 'KIT', kit), mock.patch.object(tempfile, 'tempdir', str(work))):
            patch.start()
            self.addCleanup(patch.stop)
        self.work = work
        self.manager = Owner()
        self.manager.page_senders = {}
        self.manager.draw_tools, self.manager.node = Tools(), Tools()
        self.manager.build_room = lambda: {'free_mb': 4000}
        self.service = plugin_service.Plugins(self.manager, self.root / 'data', self.root / 'esphome')
        self.service.kit_abi, self.service.http = ABI, Github({})
        self.folder = self.root / 'bus'
        self.code('fine')

    def code(self, text):
        for name, body in {'tessera-plugin.yaml': json.dumps(manifest()), 'components/bus/bus.cpp': text,
                           'translations/en.json': json.dumps(ENGLISH), 'README.md': 'A bus.'}.items():
            path = self.folder / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(body)
        self.entry('folder')

    def entry(self, source):
        made = plugin_service.known.Entry(manifest(), {'en': ENGLISH}, {}, source, 'tessera', repo='https://github.com/someone/bus',
                                          path='.', ref='a' * 40, folder=str(self.folder) if source == 'folder' else None)
        self.service.folders, self.service.links = ({'bus': made}, {}) if source == 'folder' else ({}, {'bus': made})
        self.service.store.put('hall', {'id': 'bus', 'version': '1.0.0', 'source': source, 'ref': 'a' * 40, 'state': 'active'})
        return made

    async def drawn(self):
        """The drawing asked for, run to its end."""
        build = await self.service.draw('bus', 'hall', ABI)
        while build and build.state in ('queued', 'running'):
            await asyncio.sleep(0.01)
        return build

    async def said(self):
        return (await self.service.drawings_on('hall', ABI)).get('bus')

    async def test_a_drawing_gives_the_preview_the_plugins_code(self):
        self.assertEqual((await self.said())['state'], 'can')
        build = await self.drawn()
        self.assertEqual(build.state, 'success')
        self.assertEqual([item['id'] for item in await self.service.modules_on('hall', ABI)], ['bus'])
        self.assertEqual(await self.service.module('bus', ABI, 'hall'), module())
        self.assertIsNone(await self.said(), 'there is a picture: nothing to ask')
        self.assertEqual(list(self.work.iterdir()), [], 'what it worked with is gone')

    async def test_it_is_made_once_and_again_when_the_code_changed(self):
        await self.drawn()
        self.assertIsNone(await self.service.draw('bus', 'hall', ABI))
        (self.folder / 'README.md').write_text('Another text is no other drawing.')
        self.assertIsNone(await self.service.draw('bus', 'hall', ABI))
        self.code('fine, and more')
        self.assertEqual((await self.said())['state'], 'can')
        self.assertEqual((await self.drawn()).state, 'success')
        self.assertEqual(len(list((self.root / 'data').rglob('*.wasm'))), 1, 'the drawing of the code before it is gone')

    async def test_two_clicks_are_one_drawing(self):
        self.code('hang')
        first = await self.service.draw('bus', 'hall', ABI)
        self.assertIs(await self.service.draw('bus', 'hall', ABI), first)
        self.manager.build_queue.cancel(first.id)
        while first.state in ('queued', 'running'):
            await asyncio.sleep(0.01)

    async def test_it_waits_for_a_screens_build_and_says_so(self):
        self.manager.firmware.gate = asyncio.Event()
        line = self.manager.build_queue
        line.add('install', 'hall.yaml', one_step(line, 'hall.yaml'))
        await asyncio.sleep(0)
        build = await self.service.draw('bus', 'hall', ABI)
        seen = line.view(build)
        self.assertEqual((seen['state'], seen['place'], seen['after'], seen['draws']['name']), ('queued', 1, 'hall.yaml', 'Bus'))
        self.manager.firmware.gate.set()
        while build.state in ('queued', 'running'):
            await asyncio.sleep(0.01)
        self.assertEqual(build.state, 'success')

    async def test_a_cancel_stops_the_compiler_and_is_no_failure(self):
        self.code('hang')
        build = await self.service.draw('bus', 'hall', ABI)
        while build.phase != 'build' or not list(self.work.glob('draw-*/left')):
            await asyncio.sleep(0.01)
        self.manager.build_queue.cancel(build.id)
        while build.state in ('queued', 'running'):
            await asyncio.sleep(0.01)
        self.assertEqual(build.state, 'cancelled')
        self.assertEqual(list(self.work.iterdir()), [])
        self.assertEqual((await self.said())['state'], 'can')

    async def test_what_went_wrong_is_said_and_kept_until_the_code_changes(self):
        for code, key, again in (('broken', 'code', False), ('unfit', 'unfit', False), ('killed', 'memory_out', True)):
            with self.subTest(code):
                self.code(code)
                self.assertEqual((await self.drawn()).state, 'failed')
                said = await self.said()
                self.assertEqual((said['state'], said['again']), ('failed', again))
                self.assertEqual(said['reason'].key, f'addon.errors.plugins.draw.{key}')
        self.code('fine')
        self.assertEqual((await self.said())['state'], 'can')

    async def test_too_little_memory_is_said_before_anything_is_fetched(self):
        self.manager.build_room = lambda: {'free_mb': 120}
        self.manager.draw_tools = Tools(there=False)
        self.assertEqual((await self.drawn()).state, 'failed')
        self.assertIn('120', (await self.said())['reason'])
        self.assertEqual(self.manager.draw_tools.fetched, 0)

    async def test_the_tools_are_fetched_at_the_first_drawing_only(self):
        self.manager.draw_tools = Tools(there=False)
        await self.drawn()
        self.code('fine, and more')
        await self.drawn()
        self.assertEqual(self.manager.draw_tools.fetched, 1)

    async def test_it_counts_from_nothing_to_the_end_with_and_without_tools_to_fetch(self):
        for there in (False, True):
            with self.subTest(there):
                self.manager.draw_tools, seen = Tools(there=there), []
                self.code(f'fine {there}')
                line = self.manager.build_queue
                with mock.patch.object(line, 'changed', lambda *_: seen.append(line.running[0].percent if line.running else None)):
                    await self.drawn()
                seen = [percent for percent in seen if percent is not None]
                self.assertEqual(seen, sorted(seen))
                self.assertLess(seen[0], 30)
                self.assertGreater(seen[-1], 90)

    async def test_tools_that_did_not_come_say_whether_it_was_the_disk(self):
        for error, key in ((pinned_tool.NoRoom('full'), 'disk'), (OSError('away'), 'tools')):
            with self.subTest(key):
                self.manager.draw_tools = Tools(there=False, why='no', error=error)
                await self.drawn()
                self.assertEqual((await self.said())['reason'].key, f'addon.errors.plugins.draw.{key}')

    async def test_a_module_that_is_not_this_plugins_is_never_kept(self):
        (self.root / 'kit/web/wasm/made.wasm').write_bytes(module(about={'id': 'tram', 'version': '1.0.0', 'abi': ABI}))
        self.assertEqual((await self.drawn()).state, 'failed')
        self.assertEqual((await self.said())['reason'].key, 'addon.errors.plugins.draw.refused')
        self.assertEqual(list((self.root / 'data').rglob('*.wasm')), [])

    async def test_the_compiler_gets_nothing_of_the_apps_own(self):
        self.code('secret')
        with mock.patch.dict(os.environ, {'SUPERVISOR_TOKEN': 'x'}):
            build = await self.drawn()
        self.assertIn('[]', '\n'.join(self.manager.build_queue.log(build.id)['logs']))

    async def test_what_a_browser_cannot_show_is_never_offered(self):
        entry = self.service.folders['bus']
        entry.manifest['requires'] = {'features': ['speaker']}
        self.assertEqual((await self.said())['state'], 'never')
        with self.assertRaises(ValueError):
            await self.service.draw('bus', 'hall', ABI)
        self.assertFalse(self.manager.build_queue.busy())

    async def test_a_page_from_before_an_update_is_told_to_reload(self):
        with self.assertRaises(drawing.Undrawable) as refused:
            await self.service.draw('bus', 'hall', 'f' * 16)
        self.assertEqual(refused.exception.key, 'other_editor')

    async def test_a_plugin_from_a_link_is_drawn_at_its_commit(self):
        self.entry('link')
        body = archive({f'bus-aaa/{path.relative_to(self.folder)}': path.read_bytes() for path in self.folder.rglob('*') if path.is_file()})

        async def code(entry):
            return body
        with mock.patch.object(self.service, '_code', code):
            self.assertEqual((await self.drawn()).state, 'success')
        self.assertEqual([item['id'] for item in await self.service.modules_on('hall', ABI)], ['bus'])


def archive(files, links=()):
    out = io.BytesIO()
    with tarfile.open(fileobj=out, mode='w:gz') as held:
        for name, body in files.items():
            info = tarfile.TarInfo(name)
            info.size = len(body)
            held.addfile(info, io.BytesIO(body))
        for name, to in links:
            info = tarfile.TarInfo(name)
            info.type, info.linkname = tarfile.SYMTYPE, to
            held.addfile(info)
    return out.getvalue()


class TheCode(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.to = Path(tmp.name) / 'plugin'
        self.to.mkdir()

    def names(self):
        return sorted(path.relative_to(self.to).as_posix() for path in self.to.rglob('*') if path.is_file())

    def test_only_the_plugins_own_parts_come_out_of_its_repository(self):
        drawing.unpack_code(archive({'r-1/plugins/bus/tessera-plugin.yaml': b'id: bus', 'r-1/plugins/bus/components/bus/bus.cpp': b'',
                                     'r-1/plugins/bus/README.md': b'', 'r-1/plugins/tram/tessera-plugin.yaml': b'',
                                     'r-1/plugins/bus/components/../../../../out.cpp': b'x'},
                                    [('r-1/plugins/bus/components/bus/link.cpp', '/etc/passwd')]), 'plugins/bus', self.to)
        self.assertEqual(self.names(), ['components/bus/bus.cpp', 'tessera-plugin.yaml'])
        self.assertFalse((self.to.parent / 'out.cpp').exists())

    def test_a_repository_without_it_or_too_large_says_so(self):
        for files, key in (({'r-1/README.md': b''}, 'no_code'),
                           ({'r-1/components/a.h': bytes(drawing.CODE_MAX + 1)}, 'too_large')):
            with self.subTest(key), self.assertRaises(drawing.Undrawable) as refused:
                drawing.unpack_code(archive(files), '.', self.to)
            self.assertEqual(refused.exception.key, key)


class TheTools(unittest.TestCase):
    def test_the_app_pins_the_tools_the_preview_is_made_with(self):
        sys.path.insert(0, str(ROOT / 'web/wasm'))
        import toolchain
        self.assertEqual(draw_tools.VERSION, toolchain.package(), 'run the Drawing tools workflow and pin what it prints')

    def test_the_kit_in_the_app_is_the_repositorys(self):
        import subprocess
        done = subprocess.run([sys.executable, str(ROOT / 'tools/generate_draw_kit.py'), '--check'], capture_output=True, text=True)
        self.assertEqual(done.returncode, 0, done.stdout + done.stderr)


if __name__ == '__main__':
    unittest.main()
