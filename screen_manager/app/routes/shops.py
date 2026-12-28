"""Where a board is sold (shops.py)."""
from aiohttp import web

import shops
from routes.editor import Controller


class Shops(Controller):
    def __init__(self, editor):
        super().__init__(editor)
        self.shops = shops.Shops()

    def routes(self):
        return [
            web.get('/api/shops', self.view),
            web.get('/api/shops/{board}/photo', self.photo),
        ]

    async def stop(self, app):
        await self.shops.close()

    async def view(self, request):
        return web.json_response({'shops': await self.shops.list()})

    async def photo(self, request):
        found = await self.shops.photo(request.match_info['board'])
        if found is None:
            raise web.HTTPNotFound()
        body, kind = found
        return web.Response(body=body, content_type=kind, headers={'Cache-Control': 'private, max-age=86400'})
