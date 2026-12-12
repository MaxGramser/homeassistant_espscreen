"""The SD card over the app's own addresses, with the whole of the app between (docs/STORAGE.md): the editor's requests in,
a screen that speaks the wire out (diagnostics/storage_demo.py, storage_screen.py)."""
import asyncio
import importlib.util
import json
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / 'screen_manager' / 'app'), str(ROOT / 'tests')]

try:
    from aiohttp import web
    from aiohttp.test_utils import TestClient, TestServer
    from PIL import Image  # noqa: F401
    READY = True
except ImportError:
    READY = False

if READY:
    import picture_links
    import storage
    from server import Manager, create_app
    from storage_screen import Card
    spec = importlib.util.spec_from_file_location('storage_demo', ROOT / 'diagnostics' / 'storage_demo.py')
    with patch.object(sys, 'argv', ['storage_demo.py']):
        demo = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(demo)


@unittest.skipUnless(READY, 'Run using .venv-portal/bin/python for server tests')
class StorageApi(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        self.screens = {'kitchen': demo.Demo(Card(files={'/secret plan.pdf': (b'p' * 700, 1 << 25)})), 'living': demo.Demo(),
                        'bedroom': demo.Demo(Card()), 'hall': demo.Demo(older=True)}
        self.ha = demo.home(self.screens)
        self.folder = tempfile.TemporaryDirectory()
        self.manager = Manager(self.ha, Path(self.folder.name) / 'screens.json')
        self.links = web.AppRunner(picture_links.web_app(self.manager.links, storage=self.manager.storage), access_log=None)
        await self.links.setup()
        site = web.TCPSite(self.links, '127.0.0.1', 0)
        await site.start()
        port = site._server.sockets[0].getsockname()[1]

        async def base(inbox):
            return f'http://127.0.0.1:{port}'
        self.manager.storage.base = base
        for name in ('kitchen', 'living', 'hall'):  # the bedroom has no layout yet
            self.manager.save(f'text.{name}', {'title': name, 'tiles': [{'entity': 'light.a', 'name': ''}]})
        self.client = TestClient(TestServer(create_app(self.manager, development=True)))
        await self.client.start_server()
        self.runs = [asyncio.ensure_future(self.manager.run()), asyncio.ensure_future(self.manager.storage_loop())]
        self.ha.changed.set()
        for _ in range(200):
            inventory = await (await self.client.get('/api/inventory')).json()
            self.cards = {one['id'].split('.')[1]: one['storage'] for one in inventory['screens']}
            if all(self.cards[name] and self.cards[name]['card'] for name in ('kitchen', 'living')) and self.manager.storage_online('text.kitchen'):
                break
            await asyncio.sleep(0.05)
        self.headers = {'X-Screen-CSRF': inventory['csrf'], 'Content-Type': 'application/json'}

    async def asyncTearDown(self):
        for run in self.runs:
            run.cancel()
        for name in self.screens:
            self.manager.storage.forget(f'text.{name}')
        await self.client.close()
        await self.links.cleanup()
        self.folder.cleanup()

    async def ask(self, method, path, body=None, screen='kitchen', **more):
        answer = await self.client.request(method, f'/api/screens/text.{screen}/storage{path}',
                                           headers={**self.headers, **more.pop('headers', {})}, data=json.dumps(body) if isinstance(body, dict) else body)
        return answer.status, (await answer.json() if answer.content_type == 'application/json' else await answer.read())

    async def test_the_tab_is_only_there_for_a_screen_that_can(self):
        self.assertEqual(self.cards['kitchen'] | {'card': None}, {'ready': True, 'card': None, 'layout': True})
        self.assertEqual(self.cards['kitchen']['card']['state'], 'ready')
        self.assertEqual(self.cards['living']['card'], {'state': 'empty', 'n': 1})
        self.assertIsNone(self.cards['hall'], 'a slot, and no firmware out that manages it')
        hall = next(one for one in self.manager.screens() if one['id'] == 'text.hall')
        with patch.object(storage, 'MIN_FIRMWARE', (0, 1, 0)):
            self.assertEqual(self.manager.storage_view(hall), {'ready': False, 'card': None, 'layout': True})
        with patch.object(storage, 'MIN_FIRMWARE', (99, 0, 0)):
            self.assertIsNone(self.manager.storage_view(hall), 'its update would not bring it yet')

    async def test_a_file_goes_in_pieces_and_out_again(self):
        data = bytes(range(256)) * 6000  # 1.5 MB: two pieces, each past the app's limit for any other request
        status, view = await self.ask('POST', '/uploads', {'name': 'song.mp3', 'size': len(data), 'album': False})
        self.assertEqual((status, view['state'], view['error']), (200, 'receiving', ''))
        raw = {'Content-Type': 'application/octet-stream'}
        self.assertEqual((await self.ask('PUT', f'/uploads/{view["id"]}?at=0', data[:storage.MAX_PIECE], headers=raw))[1]['state'], 'receiving')
        self.assertEqual((await self.ask('PUT', f'/uploads/{view["id"]}?at={storage.MAX_PIECE}', data[storage.MAX_PIECE:], headers=raw))[1]['state'], 'waiting')
        for _ in range(200):
            _, answer = await self.ask('POST', '/uploads/watch', {'uploads': [view['id']]})
            if answer['uploads'][0]['state'] == 'done':
                break
            await asyncio.sleep(0.02)
        self.assertEqual(self.screens['kitchen'].card.files['/song.mp3'][0], data)
        _, listed = await self.ask('POST', '/files', {})
        self.assertEqual([one['name'] for one in listed['entries']], ['secret plan.pdf', 'song.mp3'])
        self.assertFalse(any(key.startswith('_') for one in listed['entries'] for key in one), 'a path is the app\'s own')
        _, done = await self.ask('POST', '/delete', {'keys': [listed['entries'][1]['key']]})
        self.assertEqual(done, {'deleted': 1, 'failed': []})

    async def test_what_goes_wrong_is_a_sentence(self):
        status, body = await self.ask('GET', '', screen='living')
        self.assertEqual((status, body['why'], body['error']), (409, 'gone', 'The SD card was taken out of the screen.'))
        status, body = await self.ask('GET', '', screen='bedroom')
        self.assertEqual((status, body['why']), (409, 'layout'))
        for path, sent in (('/files', {'key': 'nope'}), ('/files', {'plugin': '../x'}), ('/count', {'key': 'f' * 20})):
            status, body = await self.ask('POST', path, sent)
            self.assertEqual((status, body['why']), (409, 'missing'), sent)
        self.assertEqual((await self.ask('POST', '/uploads', {'name': 'a', 'size': storage.MAX_FILE + 1}))[1]['why'], 'large')
        self.assertEqual((await self.ask('POST', '/uploads', {'name': 'a', 'size': 5}, screen='hall'))[0], 400)
        self.assertEqual((await self.ask('POST', '/delete', {'keys': []}))[0], 400)
        _, view = await self.ask('POST', '/uploads', {'name': 'a', 'size': 5, 'album': False})
        status, body = await self.ask('PUT', f'/uploads/{view["id"]}?at=0', b'x' * (storage.MAX_PIECE + 1), headers={'Content-Type': 'application/octet-stream'})
        self.assertEqual((status, body['why']), (409, 'large'))
        refused = await self.client.post('/api/screens/text.kitchen/storage/delete', json={'keys': ['x']})
        self.assertEqual(refused.status, 403, 'no change without the page\'s own token')

    async def test_a_card_that_goes_is_known_at_once(self):
        self.screens['kitchen'].pull()
        self.ha.storage_events.put_nowait({'device_id': 'kitchen'})
        for _ in range(100):
            if self.manager.storage.desk('text.kitchen').card['state'] == 'empty':
                break
            await asyncio.sleep(0.02)
        self.assertEqual(self.manager.storage.desk('text.kitchen').card['state'], 'empty')

    async def test_home_assistant_never_hears_a_name(self):
        await self.ask('POST', '/files', {})
        sent = [message for message in self.screens['kitchen'].glass.messages if message['op'] == 'storage']
        self.assertTrue(sent)
        self.assertNotIn('secret', json.dumps(self.screens['kitchen'].glass.messages))
        self.assertLessEqual(set(sent[0]), {'op', 'u', 'v', 'session', 'seq', 'rev'})


if __name__ == '__main__':
    unittest.main()
