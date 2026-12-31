"""Likes, stars and homes of the community's boards (docs/OWN_BOARDS.md, "What people think of a board"; board_numbers.py):
what goes to Tessera's website and when, and what the Boards page is told."""
import json
import sys
import tempfile
import types
import unittest
from pathlib import Path
from unittest import mock

from aiohttp import web
from aiohttp.test_utils import TestServer

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'screen_manager/app'))
import board_numbers  # noqa: E402
import feedback  # noqa: E402

KEY = 'own-desk-seven'


class Numbers(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        self.requests, self.down = [], False

        async def handle(request):
            body = await request.json() if request.can_read_body else None
            self.requests.append((request.method, request.path.removeprefix('/api/v1/addon/community-boards/'), body))
            self.bearer = request.headers.get('Authorization')
            if self.down:
                return web.Response(status=500)
            what, put = request.path.rsplit('/', 1)[-1], request.method == 'PUT'
            return web.json_response({'data': {'like': {'liked': put, 'likes': 8 if put else 7}, 'usage': {'boards': 1},
                                               'rating': {'stars': (body or {}).get('stars'), 'rating': 4.6, 'ratings': 5}}[what]})
        app = web.Application()
        app.router.add_route('*', '/{path:.*}', handle)
        server = TestServer(app)
        await server.start_server()
        self.addAsyncCleanup(server.close)
        patch = mock.patch.object(feedback, 'API', str(server.make_url('/api/v1/addon')))
        patch.start()
        self.addCleanup(patch.stop)
        home = tempfile.TemporaryDirectory()
        self.addCleanup(home.cleanup)
        self.home, self.screens = Path(home.name), ['kitchen.yaml']
        self.stats = {'format': 1, 'boards': {'desk-seven': {'likes': 7, 'rating': 4.5, 'ratings': 4, 'homes': 3}}}
        self.numbers = self.start()

    def start(self):
        listed = {'desk-seven': {'id': 'desk-seven'}, 'round-two': {'id': 'round-two'}}

        async def read(url, kept, limit):
            return self.stats
        community = types.SimpleNamespace(entry=lambda ident: listed[ident], listed_as=lambda record: listed.get(record['id']))
        boards = types.SimpleNamespace(community=community, users=lambda key: self.screens if key == KEY else [], records={
            KEY: {'id': 'desk-seven', 'shape': {'own': {'version': '1.2'}}},
            'own-round-two': {'id': 'round-two', 'shape': {'own': {'version': '1'}}},
            'own-mine': {'id': 'mine', 'shape': {'own': {'version': '3'}}}})
        return board_numbers.BoardNumbers(self.home, boards, read)

    async def shown(self, ident='desk-seven'):
        await self.numbers.refresh()
        return self.numbers.view([{'id': ident}])['boards'][0]

    async def test_the_page_shows_the_public_numbers_and_which_board_a_screen_here_has(self):
        self.assertEqual({'id': 'desk-seven', 'likes': 7, 'rating': 4.5, 'ratings': 4, 'homes': 3, 'liked': False, 'stars': None, 'here': True},
                         await self.shown())
        self.assertEqual({'id': 'round-two', 'likes': 0, 'rating': None, 'ratings': 0, 'homes': 0, 'liked': False, 'stars': None, 'here': False},
                         await self.shown('round-two'))
        self.assertEqual([], self.requests)   # looking asks the website nothing

    async def test_numbers_that_do_not_read_are_none(self):
        self.stats['boards'] = {'desk-seven': {'likes': 'many', 'rating': True, 'ratings': -1}, 'round-two': 'x'}
        shown = await self.shown()
        self.assertEqual([0, None, 0, 0], [shown[name] for name in board_numbers.NAMES])

    async def test_a_like_asks_once_shows_at_once_and_is_taken_back(self):
        await self.numbers.refresh()
        with self.assertRaisesRegex(ValueError, 'Agree first'):
            await self.numbers.like('desk-seven', True)
        self.assertEqual([], self.requests)
        told = await self.numbers.like('desk-seven', True, consent=True)
        self.assertEqual((8, True, 4.5), (told['likes'], told['liked'], told['rating']))
        self.assertEqual(('PUT', 'desk-seven/like', None), self.requests[-1])
        self.assertTrue((await self.numbers.like('round-two', True))['liked'])
        self.assertFalse((await self.numbers.like('desk-seven', False))['liked'])
        self.assertEqual({'round-two'}, set(json.loads((self.home / 'board_likes.json').read_text())['liked']))
        with self.assertRaises(KeyError):
            await self.numbers.like('unlisted', True)

    async def test_stars_are_for_a_board_a_screen_here_has_and_go_with_its_version(self):
        with self.assertRaisesRegex(ValueError, 'screen with this board'):
            await self.numbers.rate('round-two', 5)
        told = await self.numbers.rate('desk-seven', 5)
        self.assertEqual((5, 4.6, 5), (told['stars'], told['rating'], told['ratings']))
        self.assertEqual(('PUT', 'desk-seven/rating', {'stars': 5, 'version': '1.2'}), self.requests[-1])
        self.screens = []
        self.assertIsNone((await self.numbers.rate('desk-seven', None))['stars'])
        self.assertEqual(('DELETE', 'desk-seven/rating', None), self.requests[-1])

    async def test_counting_is_off_until_a_yes_and_names_only_listed_boards_with_a_screen(self):
        await self.numbers.tick()
        self.assertEqual([], self.requests)
        await self.numbers.count(True)
        self.assertEqual([('PUT', 'usage', {'boards': [{'id': 'desk-seven', 'version': '1.2'}]})], self.requests)
        await self.numbers.tick()
        self.assertEqual(1, len(self.requests))
        await self.numbers.count(False)
        self.assertEqual(('DELETE', 'usage', None), self.requests[-1])
        self.assertFalse(self.start().liker.counting())

    async def test_a_yes_for_plugins_is_none_for_boards_and_the_keys_differ(self):
        plugins = self.home / 'plugin_likes.json'
        plugins.write_text(json.dumps({'version': 1, 'key': 'a' * 64, 'consented': True, 'counting': True}))
        self.numbers = self.start()
        self.assertEqual({'consented': False, 'counting': False, 'usable': True}, self.numbers.view([])['sharing'])
        await self.numbers.count(True)
        self.assertNotIn('a' * 64, self.bearer)

    async def test_what_does_not_go_out_is_said_and_changes_nothing(self):
        self.down = True
        with self.assertRaisesRegex(ValueError, 'did not go out'):
            await self.numbers.like('desk-seven', True, consent=True)
        with self.assertRaisesRegex(ValueError, 'did not go out'):
            await self.numbers.rate('desk-seven', 4)
        shown = await self.shown()
        self.assertEqual([7, False, None], [shown[name] for name in ('likes', 'liked', 'stars')])


if __name__ == '__main__':
    unittest.main()
