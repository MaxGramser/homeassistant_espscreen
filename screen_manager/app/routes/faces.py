"""The pictures of tiles the app keeps for the next browser, and draws ahead (face_store.py, faces_ahead.py)."""
import asyncio

from aiohttp import web

import face_store
import faces_ahead
from routes.editor import Controller, in_parts


class Faces(Controller):
    def routes(self):
        return [
            web.post('/api/faces/look', self.look),
            web.post('/api/faces/keep', self.keep),
            web.get('/api/faces/ahead', self.ahead),
            web.put('/api/faces/ahead', self.switch_ahead),
            web.post('/api/faces/ahead', self.take_ahead),
        ]

    async def look(self, request):
        """What the app keeps of the editor's pictures (face_store.py): the names kept for a glass, or with `keys` those
        pictures themselves. Reading files, so off the loop."""
        data = await request.json()
        glass, keys = data.get('glass'), data.get('keys')
        if not isinstance(glass, str) or not 0 < len(glass) <= 512:
            raise ValueError('glass')
        if keys is None:
            await asyncio.to_thread(self.manager.ahead.asked, glass)
            return web.json_response({'have': await asyncio.to_thread(self.manager.faces.names, glass)})
        if not isinstance(keys, list):
            raise ValueError('keys')
        return web.json_response({'faces': await asyncio.to_thread(self.manager.faces.look, glass, keys)})

    async def keep(self, request):
        """Pictures a browser drew."""
        body = await in_parts(request, face_store.MOST_REQUEST)
        if not isinstance(body, dict):
            raise ValueError('faces')
        return web.json_response({'kept': await asyncio.to_thread(self.manager.faces.keep, body.get('glass'), body.get('faces'))})

    async def ahead(self, request):
        """Settings, Drawing the tiles: whether the app draws ahead, and how much of what it was handed stands ready."""
        return web.json_response(await self.manager.ahead.view())

    async def switch_ahead(self, request):
        self.manager.ahead.choice.set((await request.json()).get('on'))
        return web.json_response(await self.manager.ahead.view())

    async def take_ahead(self, request):
        """The layouts an editor would have its firmware draw, to be drawn while nobody is there (faces_ahead.py)."""
        body = await in_parts(request, faces_ahead.MOST_REQUEST)
        if not isinstance(body, dict):
            raise ValueError('ahead')
        return web.json_response({'faces': await asyncio.to_thread(self.manager.ahead.take, body)})
