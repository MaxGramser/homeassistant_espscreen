"""The app draws the editor's tiles for a browser that cannot (screen_manager/app/face_drawer.py, node_runtime.py,
drawer/draw.mjs; docs/EMULATOR_ARCHITECTURE.md, "Who draws"): one process that comes when it is asked and goes when it is
not, Node fetched at one version and never run when it is another file, and pages that come back as the firmware drew them.
That its pictures are the browser's to the pixel is web/wasm/test_app_draws.mjs; the editor's side is
web/tests/app-draws.spec.ts."""
import asyncio
import base64
import contextlib
import hashlib
import importlib.util
import io
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import tarfile
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
APP = ROOT / 'screen_manager/app'
sys.path.insert(0, str(APP))
import face_drawer  # noqa: E402
import node_runtime  # noqa: E402

HAS_AIOHTTP = importlib.util.find_spec('aiohttp') is not None
if HAS_AIOHTTP:
    from aiohttp import web
    from aiohttp.test_utils import TestClient, TestServer
    from manager import Manager
    from server import create_app
    from test_screen_owned_settings import fake_ha

GLASS = {'width': 480, 'height': 480, 'dpi': 170, 'columns': 2, 'rows': 3, 'inks': 0, 'pictures': True, 'dark': False, 'profile': 'guition'}

# Stands in for Node: it answers as drawer/draw.mjs does, by what the question says in `bundle.play`, and tells how it was
# started. A page whose card waits gets its picture two questions after it was asked: first the firmware's question is
# answered, then the picture itself comes in.
FAKE = '''#!{python}
import json, os, sys
for line in sys.stdin:
    said = json.loads(line)
    play = said.get('bundle', {{}}).get('play', '')
    if play == 'end': sys.exit(1)
    if play == 'wrong': print(json.dumps({{'id': said['id'], 'error': 'no such glass'}}), flush=True); continue
    only, stay = said.get('only', -1), said.get('stay', False)
    told = [one for one in said.get('packets') or [] if one['packet']]
    pages = []
    for at in ([only] if only >= 0 else range(len(said['have']))):
        waits = play == 'pictures' and at == 1 and not said.get('pixels')
        looks = 100 + at + (50 if play == 'pictures' and at == 1 and not waits else 0)
        pages.append({{'at': at, 'looks': looks, 'glass': 7, 'cards': [{{'i': at, 'slot': at * 6, **({{'wait': True}} if waits else {{}})}}],
                      **({{}} if said['have'][at] == looks else {{'png': f'page {{at}} {{looks}}'}})}})
    asks = [{{'service': 'esphome.screen_camera', 'data': {{}}, 'to': 's'}}] if stay and pages[0]['cards'][0].get('wait') and not told else []
    images = [{{'id': 3, 'url': 'http://firmware-preview.invalid/abc.bmp', 'to': 's'}}] if told else []
    print(json.dumps({{'id': said['id'], 'pages': pages, 'asks': asks, 'images': images, 'pid': os.getpid(),
                      'env': sorted(os.environ), 'args': sys.argv[1:], 'said': {{k: said.get(k) for k in ('plugins', 'packets', 'pixels', 'only', 'stay')}}}}), flush=True)
'''


class A:
    """A Node that is there (or not)."""
    def __init__(self, path): self.at = path
    def path(self): return self.at


class Process(unittest.IsolatedAsyncioTestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.node = Path(folder.name) / 'node'
        self.node.write_text(FAKE.format(python=sys.executable))
        self.node.chmod(0o755)
        self.drawer = face_drawer.FaceDrawer(A(str(self.node)), ROOT / 'screen_manager/app/static', idle=60, free=lambda: None)
        self.heard = []
        real = self.drawer._ask

        async def ask(said):
            answer = await real(said)
            self.heard.append(answer)
            return answer
        self.drawer._ask = ask

    async def asyncTearDown(self):
        await self.drawer.close()

    def question(self, pages=2, play='', **more):
        return face_drawer.Question(said={'glass': GLASS, 'plugins': [], 'bundle': {'play': play}}, have=[0] * pages, **more)

    async def test_one_process_for_every_question_with_nothing_of_the_apps(self):
        first = await self.drawer.draw(self.question())
        self.assertEqual([page['png'] for page in first['pages']], ['page 0 100', 'page 1 101'])
        self.assertFalse(first['waits'])
        again = self.question()
        again.have = [page['looks'] for page in first['pages']]
        second = await self.drawer.draw(again)
        self.assertEqual([('png' in page) for page in second['pages']], [False, False], 'a page that did not change comes without its picture')
        self.assertEqual(self.heard[0]['pid'], self.heard[1]['pid'])
        # No token of Home Assistant's, no key: whatever a plugin's code could reach, there is nothing to find. And Node is
        # told to read the editor's build and its own script, and to do nothing else.
        self.assertLessEqual(set(self.heard[0]['env']), {'LC_CTYPE', '__CF_USER_TEXT_ENCODING', 'PWD', 'SHLVL', '_'})
        flags = [flag for flag in self.heard[0]['args'] if flag.startswith('--')]
        self.assertEqual(flags[:2], ['--permission', '--disallow-code-generation-from-strings'])
        self.assertEqual({flag.partition('=')[0] for flag in flags[2:]}, {'--allow-fs-read'})

    async def test_it_goes_when_nobody_asks_and_comes_back(self):
        self.drawer.idle = 0.05
        await self.drawer.draw(self.question())
        process = self.drawer.process
        await asyncio.wait_for(process.wait(), 5)
        self.assertIsNone(self.drawer.process)
        await self.drawer.draw(self.question())
        self.assertNotEqual(self.heard[0]['pid'], self.heard[1]['pid'])

    async def test_it_does_not_begin_on_a_machine_that_is_full(self):
        self.drawer.free = lambda: 180
        with self.assertRaisesRegex(face_drawer.Unable, '180 MB of memory is free'):
            await self.drawer.draw(self.question())
        self.assertIsNone(self.drawer.process)
        self.drawer.free = lambda: 900
        self.assertEqual(len((await self.drawer.draw(self.question()))['pages']), 2)

    async def test_what_ends_or_fails_is_said_and_the_next_question_is_answered(self):
        for play, why in (('end', 'it ended'), ('wrong', 'no such glass')):
            with self.assertRaisesRegex(face_drawer.Unable, why):
                await self.drawer.draw(self.question(play=play))
            self.assertEqual(len((await self.drawer.draw(self.question()))['pages']), 2, play)
        self.drawer.stop()
        self.drawer.node = A(None)
        with self.assertRaisesRegex(face_drawer.Unable, 'there is no Node'):
            await self.drawer.draw(self.question())
        self.drawer.node = A('/nowhere/node')
        with self.assertRaisesRegex(face_drawer.Unable, 'does not start'):
            await self.drawer.draw(self.question())

    async def test_a_cards_own_picture_is_fetched_while_its_page_stands(self):
        async def reply(asked):
            self.assertEqual(asked['service'], 'esphome.screen_camera')
            return {'op': 'camera', 'u': 'http://firmware-preview.invalid/abc.bmp'}

        async def picture(url):
            self.assertEqual(url, 'http://firmware-preview.invalid/abc.bmp')
            return b'BM'
        # Quick: the pages as they stand, and that one of them waits.
        quick = await self.drawer.draw(self.question(3, 'pictures', reply=reply, picture=picture))
        self.assertEqual((len(self.heard), quick['waits']), (1, True))
        patient = await self.drawer.draw(self.question(3, 'pictures', patient=True, reply=reply, picture=picture))
        self.assertFalse(patient['waits'])
        self.assertEqual([page['png'] for page in patient['pages']], ['page 0 100', 'page 1 151', 'page 2 102'])
        # All of it on the one page that waited, which is never turned meanwhile.
        rounds = [answer['said'] for answer in self.heard[2:]]
        self.assertEqual([(said['only'], said['stay']) for said in rounds], [(1, True)] * 3)
        self.assertEqual(rounds[1]['packets'][0], {'to': 's', 'packet': {'op': 'camera', 'u': 'http://firmware-preview.invalid/abc.bmp'}})
        self.assertEqual(rounds[2]['pixels'], [{'to': 's', 'id': 3, 'bytes': base64.b64encode(b'BM').decode()}])

    async def test_a_picture_nobody_gives_holds_up_no_one(self):
        async def nothing(asked): return None
        with patch.object(face_drawer, 'PAGE_PATIENCE', 0.3):
            answer = await self.drawer.draw(self.question(3, 'pictures', patient=True, reply=nothing))
        self.assertTrue(answer['waits'])
        self.assertEqual(len(answer['pages']), 3)

        # Somebody else has a question: the one that waits for a picture gives way at once.
        async def slow(asked):
            await asyncio.sleep(0.05)
        with patch.object(face_drawer, 'PAGE_PATIENCE', 30), patch.object(face_drawer, 'PATIENCE', 30):
            waiting = asyncio.create_task(self.drawer.draw(self.question(3, 'pictures', patient=True, reply=slow)))
            await asyncio.sleep(0.2)
            other = await asyncio.wait_for(self.drawer.draw(self.question()), 5)
            self.assertEqual(len(other['pages']), 2)
            self.assertTrue((await asyncio.wait_for(waiting, 5))['waits'])

    async def test_a_slow_answer_holds_up_nobody_and_still_arrives(self):
        given = asyncio.Event()

        def answers(op):
            async def reply(asked):
                await given.wait()
                return {'op': op}
            return reply
        with patch.object(face_drawer, 'PAGE_PATIENCE', 0.3), patch.object(face_drawer, 'TOGETHER', 0.05):
            for op in ('camera', 'plugin'):
                answer = await asyncio.wait_for(self.drawer.draw(self.question(3, 'pictures', patient=True, reply=answers(op))), 5)
                self.assertTrue(answer['waits'], 'it went without it')
        self.assertFalse(any(answer['said']['packets'] for answer in self.heard))
        given.set()
        await asyncio.sleep(0.05)
        # What a plugin asked is of use whatever is drawn next; a picture only to a page that stands.
        await self.drawer.draw(self.question())
        self.assertEqual({one['packet']['op'] for one in self.heard[-1]['said']['packets']}, {'plugin'})
        with patch.object(face_drawer, 'PAGE_PATIENCE', 0.3):
            await self.drawer.draw(self.question(3, 'pictures', patient=True))
        with_picture = [answer['said'] for answer in self.heard if {'to': 's', 'packet': {'op': 'camera'}} in (answer['said']['packets'] or [])]
        self.assertEqual([(said['only'], said['stay']) for said in with_picture], [(1, True)])
        # Nor is a picture's own body lost that comes after the page was let go.
        given.clear()

        async def picture(url):
            await given.wait()
            return b'BM'
        async def at_once(asked): return {'op': 'camera'}
        with patch.object(face_drawer, 'PAGE_PATIENCE', 0.3), patch.object(face_drawer, 'TOGETHER', 0.05):
            await self.drawer.draw(self.question(3, 'pictures', patient=True, reply=at_once, picture=picture))
            given.set()
            await asyncio.sleep(0.05)
            self.assertFalse((await self.drawer.draw(self.question(3, 'pictures', patient=True, reply=at_once, picture=picture)))['waits'])
        # A process that ended has nobody to give it to.
        self.drawer.owed[0].append({'to': 's', 'packet': {'op': 'plugin'}})
        self.drawer.stop()
        self.assertEqual(self.drawer.owed, ([], []))

    async def test_a_plugins_code_goes_along_once(self):
        question = self.question()
        question.said['plugins'], question.modules = [{'id': 'bus', 'key': 'bus@1'}], {'bus@1': 'CODE'}
        await self.drawer.draw(question)
        await self.drawer.draw(question)
        self.assertEqual([answer['said']['plugins'] for answer in self.heard],
                         [[{'id': 'bus', 'key': 'bus@1', 'module': 'CODE'}], [{'id': 'bus', 'key': 'bus@1'}]])
        # A new process has none of it.
        self.drawer.stop()
        await self.drawer.draw(question)
        self.assertIn('module', self.heard[-1]['said']['plugins'][0])

    async def test_an_asker_that_went_away_leaves_no_answer_for_the_next(self):
        task = asyncio.create_task(self.drawer.draw(self.question(5)))
        for _ in range(200):
            await asyncio.sleep(0.005)
            if self.drawer.process:
                break
        task.cancel()
        with contextlib.suppress(asyncio.CancelledError):
            await task
        self.assertEqual(len((await self.drawer.draw(self.question(2)))['pages']), 2)
        self.assertEqual(self.drawer.line, 0)

    def test_only_a_glass_a_screen_could_have(self):
        self.assertEqual(face_drawer.glass_of({**GLASS, 'more': 1}), GLASS)
        for form in ('rectangle', 'round'):
            self.assertEqual(face_drawer.glass_of({**GLASS, 'form': form}), {**GLASS, 'form': form})
        for wrong in ({'width': 100_000}, {'height': '480'}, {'dpi': 0}, {'columns': 9}, {'rows': True}, {'inks': -1}, {'profile': '../x'}, {'profile': None}, {'form': 'oval'}, {'form': None}):
            with self.assertRaises(ValueError, msg=str(wrong)):
                face_drawer.glass_of({**GLASS, **wrong})
        with self.assertRaises(ValueError):
            face_drawer.glass_of(None)


@unittest.skipUnless(HAS_AIOHTTP, 'Run using .venv-portal/bin/python for server tests')
class Fetching(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.data, self.served = Path(folder.name), 0
        self.archive = self.packed(f'#!/bin/sh\necho v{node_runtime.VERSION}\n')

        async def give(request):
            self.served += 1
            return web.Response(body=self.archive) if self.archive is not None else web.Response(status=503)
        app = web.Application()
        app.router.add_get('/{name}', give)
        self.server = TestServer(app)
        await self.server.start_server()
        self.addAsyncCleanup(self.server.close)
        with patch.dict(os.environ):
            os.environ.pop('DRAWER_NODE', None)

    def packed(self, program, name='bin/node'):
        body, held = program.encode(), io.BytesIO()
        with tarfile.open(fileobj=held, mode='w:xz') as archive:
            for path, content in ((f'node-v{node_runtime.VERSION}-linux-arm64/README.md', b'words'), (f'node-v{node_runtime.VERSION}-linux-arm64/{name}', body)):
                info = tarfile.TarInfo(path)
                info.size, info.mode = len(content), 0o755
                archive.addfile(info, io.BytesIO(content))
        return held.getvalue()

    def runtime(self, digest=None, size=None):
        build = ('linux-arm64', digest or hashlib.sha256(self.archive).hexdigest(), size or len(self.archive))
        with patch.dict(node_runtime.BUILDS, {'aarch64': build}):
            return node_runtime.NodeRuntime(self.data, 'aarch64', f"{self.server.make_url('/')}node-{{version}}-{{build}}")

    async def test_it_is_fetched_once_tried_and_kept(self):
        with patch.dict(os.environ):
            os.environ.pop('DRAWER_NODE', None)
            node = self.runtime()
            self.assertIsNone(node.path())
            old = self.data / 'drawer/node-22.0.0'
            old.parent.mkdir(parents=True)
            old.write_text('the version of the app before')
            self.assertEqual((node.want(), node.want()), ('', ''), 'on its way, and asked for once')
            await node.task
            self.assertEqual((self.served, node.percent()), (1, 99))
            self.assertEqual(node.path(), str(self.data / 'drawer' / f'node-{node_runtime.VERSION}'))
            self.assertEqual([path.name for path in (self.data / 'drawer').iterdir()], [f'node-{node_runtime.VERSION}'], 'the archive and the older one went')
            # After a restart of the app it is there.
            self.assertEqual(self.runtime().path(), node.path())

    async def test_another_file_is_never_run(self):
        with patch.dict(os.environ):
            os.environ.pop('DRAWER_NODE', None)
            for wrong, why in ((self.runtime(digest='0' * 64), 'not the file'), (self.runtime(size=10), 'larger than it should be')):
                with self.assertLogs('screen_manager', 'WARNING'):
                    wrong.want()
                    await wrong.task
                self.assertIsNone(wrong.path())
                self.assertRegex(wrong.want(), why)
                self.assertEqual(list((self.data / 'drawer').iterdir()), [])
            # One that says another version, as a program that does not run here would.
            self.archive = self.packed('#!/bin/sh\necho no such library\nexit 127\n')
            broken = self.runtime()
            with self.assertLogs('screen_manager', 'WARNING'):
                broken.want()
                await broken.task
            self.assertRegex(broken.want(), 'does not run here: no such library')
            self.assertIsNone(broken.path())
            self.archive = self.packed('x', 'bin/other')
            empty = self.runtime()
            with self.assertLogs('screen_manager', 'WARNING'):
                empty.want()
                await empty.task
            self.assertRegex(empty.want(), 'no program')

    async def test_a_home_without_internet_is_told_why_and_asks_again_later(self):
        node = self.runtime()
        self.archive = None
        with self.assertLogs('screen_manager', 'WARNING'):
            node.want()
            await node.task
        self.assertEqual((node.want(), self.served), ('nodejs.org answered 503', 1), 'not asked again at once')
        node.failed_at -= node_runtime.PAUSE + 1
        self.archive = self.packed(f'#!/bin/sh\necho v{node_runtime.VERSION}\n')
        self.assertEqual(node.want(), '')
        await node.task
        self.assertTrue(Path(node.file).is_file())

    async def test_a_full_disk_and_a_machine_without_a_build(self):
        node = self.runtime()
        with patch.object(shutil, 'disk_usage', return_value=shutil._ntuple_diskusage(10 << 30, 10 << 30, 5 << 20)), self.assertLogs('screen_manager', 'WARNING'):
            node.want()
            await node.task
        self.assertEqual(node.want(), '5 MB of disk is free, 300 MB is needed')
        self.assertEqual(self.served, 0)
        with patch.dict(os.environ):
            os.environ.pop('DRAWER_NODE', None)
            other = node_runtime.NodeRuntime(self.data, 'riscv64')
            self.assertRegex(other.want(), 'no Node for this machine')
            os.environ['DRAWER_NODE'] = '/opt/node'
            self.assertEqual(other.path(), '/opt/node')


class Pinned(unittest.TestCase):
    def test_node_is_one_version_and_one_file_for_every_machine_the_app_is_for(self):
        self.assertRegex(node_runtime.VERSION, r'^\d+\.\d+\.\d+$')
        # config.yaml says which machines the app is for, by Home Assistant's names for them.
        arches = re.search(r'^arch: \[(.*)\]$', (ROOT / 'screen_manager/config.yaml').read_text(), re.M)[1].split(', ')
        self.assertEqual(set(node_runtime.BUILDS), {{'aarch64': 'aarch64', 'amd64': 'x86_64'}[arch] for arch in arches})
        for build, digest, size in node_runtime.BUILDS.values():
            self.assertRegex(digest, r'^[0-9a-f]{64}$')
            self.assertGreater(size, 10 << 20)
            self.assertIn(build, node_runtime.URL.format(version=node_runtime.VERSION, build=build))


def real_node():
    """A Node that knows its permission model, as the one the app fetches does; None on a machine without one."""
    node = os.environ.get('DRAWER_NODE') or shutil.which('node')
    said = subprocess.run([node, '--version'], capture_output=True, text=True).stdout if node else ''
    found = re.match(r'v(\d+)\.(\d+)', said)
    return node if found and (int(found[1]), int(found[2])) >= (22, 13) else None


@unittest.skipUnless(HAS_AIOHTTP and real_node(), 'needs aiohttp and Node 22.13 or newer')
class TheRoute(unittest.IsolatedAsyncioTestCase):
    """The app as the editor asks it, with the real firmware behind it."""
    async def asyncSetUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        (Path(folder.name) / 'screens.json').write_text(json.dumps({'version': 1, 'screens': {}}))
        self.manager = Manager(fake_ha(), Path(folder.name) / 'screens.json')
        self.manager.ha.states.update({'light.a': {'state': 'on', 'attributes': {'friendly_name': 'Lamp', 'brightness': 128}}})
        self.client = TestClient(TestServer(create_app(self.manager, True)))
        await self.client.start_server()
        self.addAsyncCleanup(self.client.close)
        self.headers = {'X-Screen-CSRF': (await (await self.client.get('/api/inventory?light=1')).json())['csrf']}
        page = lambda number, tiles: {'id': f'{number:016x}', 'navigation': {'excludeFromPagination': False}, 'tiles': tiles,  # noqa: E731
                                      'topbar': {'leading': [], 'title': {'source': 'screen'}, 'trailing': []}}
        lamp = {'id': 'a' * 16, 'content': {'kind': 'entity', 'entityId': 'light.a'}, 'interaction': {}, 'appearance': {'label': 'Desk'},
                'placement': {'row': 0, 'column': 0, 'columns': 1, 'rows': 1}}
        self.asked = {'shape': {'width': 480, 'height': 480, 'columns': 2, 'rows': 3, 'board': 'guition'}, 'cards': True,
                      'layout': {'title': 'Hall', 'homePageId': f'{1:016x}', 'pages': [page(1, [lamp]), page(2, [])]},
                      'glass': GLASS, 'language': 'nl', 'settings': {'name': 'Hall', 'values': {}}, 'offset': 3600}

    async def ask(self, **more):
        response = await self.client.post('/api/firmware-preview/draw', json={**self.asked, **more}, headers=self.headers)
        return response.status, await response.json()

    async def test_a_layout_comes_back_as_its_pages(self):
        with patch.dict(os.environ, DRAWER_NODE=real_node()):
            status, answer = await self.ask()
            self.assertEqual((status, answer.get('why')), (200, None), answer)
            self.assertEqual([page['at'] for page in answer['pages']], [0, 1])
            self.assertEqual([len(page['cards']) for page in answer['pages']], [1, 0])
            card = answer['pages'][0]['cards'][0]
            self.assertGreater(min(card['w'], card['h']), 50)
            for page in answer['pages']:
                body = base64.b64decode(page['png'])
                self.assertEqual(body[:8], b'\x89PNG\r\n\x1a\n')
                self.assertEqual(struct.unpack('>II', body[16:24]), (480, 480))
            self.assertNotEqual(answer['pages'][0]['looks'], answer['pages'][1]['looks'])
            # Asked again: nothing changed, so nothing is sent; one page alone; and another value is another picture.
            have = [page['looks'] for page in answer['pages']]
            _, again = await self.ask(have=have)
            self.assertEqual(['png' in page for page in again['pages']], [False, False])
            _, one = await self.ask(only=1)
            self.assertEqual([page['at'] for page in one['pages']], [1])
            self.manager.ha.states['light.a']['state'] = 'off'
            _, changed = await self.ask(have=have)
            self.assertEqual(['png' in page for page in changed['pages']], [True, False])
            # A tile no layout takes is named, as firmware_preview does; a glass no screen has is refused.
            broken = json.loads(json.dumps(self.asked['layout']))
            broken['pages'][0]['tiles'][0]['content']['entityId'] = 'nothing.at_all'
            self.assertIn('0', (await self.ask(layout=broken))[1]['refused'])
            self.assertEqual((await self.ask(glass={**GLASS, 'width': 99999}))[0], 400)
            self.assertEqual(self.manager.ha.calls, [], 'looking at a page does nothing at home')

    async def test_until_node_is_in_it_says_how_far_that_is(self):
        with patch.object(self.manager, 'node') as node:
            node.path.return_value, node.want.return_value, node.percent.return_value = None, '', 40
            self.assertEqual(await self.ask(), (200, {'state': 'preparing', 'percent': 40}))
            node.want.return_value = 'nodejs.org answered 503'
            self.assertEqual(await self.ask(), (200, {'state': 'unable', 'why': 'nodejs.org answered 503'}))
        self.manager.drawer.node, self.manager.drawer.free = A(real_node()), lambda: 100
        with patch.dict(os.environ, DRAWER_NODE=real_node()):
            self.assertEqual((await self.ask())[1]['state'], 'unable')


if __name__ == '__main__':
    unittest.main()
