"""Boards of someone's own (docs/OWN_BOARDS.md): adding, reading again and forgetting one, the board of a screen, and the
package to make one with."""
import asyncio
import contextlib

from aiohttp import web

import build_cache
import own_boards
from core import REF, SHAPES, board_of, channel, ref
from i18n import t
from routes.editor import Controller


class Boards(Controller):
    def routes(self):
        return [
            web.get('/api/boards/own', self.listed),
            web.post('/api/boards/own', self.add),
            web.post('/api/boards/own/file', self.add_file),
            web.get('/api/boards/community', self.community),
            web.get('/api/boards/community/{board}/photo', self.photo),
            web.put('/api/boards/community/counting', self.counting),
            web.put('/api/boards/community/{board}/like', self.like),
            web.put('/api/boards/community/{board}/rating', self.rate),
            web.get('/api/boards/helper', self.helper),
            web.delete('/api/boards/own/{board}', self.forget),
            web.get('/api/screens/{inbox}/board', self.of_screen),
            web.post('/api/screens/{inbox}/board/update', self.update_screen),
        ]

    async def start(self, app):
        self.tasks = [asyncio.create_task(self.manager.own_boards.recompute()), asyncio.create_task(self.manager.board_numbers.counting())]

    async def stop(self, app):
        for task in self.tasks:
            task.cancel()
            with contextlib.suppress(asyncio.CancelledError):
                await task

    async def listed(self, request):
        boards = self.manager.own_boards
        return web.json_response({'boards': [boards.view(key) for key in boards.records], 'folders': boards.folders()})

    async def community(self, request):
        """The boards other people keep up (community_boards.py) and what people think of them (board_numbers.py), for the
        Boards page and New screen."""
        boards, numbers = self.manager.own_boards, self.manager.board_numbers
        await asyncio.gather(boards.community.refresh(force=request.query.get('refresh') == '1'), numbers.refresh())
        return web.json_response(numbers.view(boards.community.view(set(boards.records))))

    @staticmethod
    async def _asked(request, name, sound):
        """The fields of a request, of which `name` has to be `sound`."""
        data = await request.json()
        if not isinstance(data, dict) or name not in data or not sound(data[name]):
            raise ValueError(t('addon.errors.plugins.request'))
        return data

    async def like(self, request):
        data = await self._asked(request, 'like', lambda like: isinstance(like, bool))
        return web.json_response(await self.manager.board_numbers.like(request.match_info['board'], data['like'], data.get('consent') is True))

    async def rate(self, request):
        data = await self._asked(request, 'stars', lambda stars: stars is None or (type(stars) is int and 1 <= stars <= 5))
        return web.json_response(await self.manager.board_numbers.rate(request.match_info['board'], data['stars']))

    async def counting(self, request):
        data = await self._asked(request, 'on', lambda on: isinstance(on, bool))
        await self.manager.board_numbers.count(data['on'])
        return web.json_response({'sharing': self.manager.board_numbers.view([])['sharing']})

    async def photo(self, request):
        """The photo of one, served by the app: the editor shows no picture of another address."""
        found = await self.manager.own_boards.community.photo(request.match_info['board'])
        if found is None:
            raise web.HTTPNotFound()
        return web.Response(body=found[0], content_type=found[1])

    async def add(self, request):
        return web.json_response(await self.manager.own_boards.add(await request.json()))

    async def add_file(self, request):
        """A zip a maker sent, as the body of the request (at most 128 KB, as every request)."""
        return web.json_response(await self.manager.own_boards.add_zip(await request.read()))

    async def forget(self, request):
        self.manager.own_boards.forget(request.match_info['board'])
        return web.json_response({'ok': True})

    async def helper(self, request):
        body, name = await asyncio.to_thread(own_boards.helper_zip, build_cache.esphome_version() or '', ref() if channel() else REF)
        return web.Response(body=body, content_type='application/zip', headers={'Content-Disposition': f'attachment; filename="{name}"'})

    def _board(self, inbox):
        """(the key of a screen's own board, its YAML)."""
        screen = self.manager.screen(inbox)
        profile, _ = self.manager.updates.resolve(screen) if screen else (None, None)
        package = (self.manager.firmware.profile_names().get(profile) or {}).get('package') if profile else None
        key = package or board_of(screen or {})
        if not profile or key not in self.manager.own_boards.records or key not in SHAPES:
            raise ValueError(t('addon.errors.boards.unknown'))
        return key, profile

    async def of_screen(self, request):
        """The screen's board and whether its maker has a newer one, or why that could not be asked."""
        key, profile = self._board(request.match_info['inbox'])
        problem = None
        try:
            await self.manager.own_boards.refresh(key)
        except ValueError as error:
            problem = str(error)
        return web.json_response({**self.manager.own_boards.on_screen(key, profile), 'problem': problem})

    async def update_screen(self, request):
        """The newest file of its board on a screen, built and sent as an update."""
        inbox = request.match_info['inbox']
        key, profile = self._board(inbox)
        await self.manager.own_boards.refresh(key, force=True)
        return web.json_response(self.manager.updates.start(
            inbox, again=lambda: self.manager.firmware.save_board(profile, key)))
