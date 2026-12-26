"""The icons a screen has besides the fixed set (screen_icons.py, docs/ICONS.md)."""
from aiohttp import web

import tile_icons
from routes.editor import Controller


class Icons(Controller):
    def routes(self):
        return [
            web.get('/api/icons', self.everything),
            web.get('/api/screens/{inbox}/icons', self.view),
            web.put('/api/screens/{inbox}/icons', self.choose),
            web.post('/api/screens/{inbox}/icons/build', self.build),
            web.post('/api/screens/{inbox}/icons/everywhere', self.everywhere),
        ]

    # The icons a screen takes on top of the fixed set (screen_icons.py, docs/ICONS.md).
    async def everything(self, request):
        return web.json_response({'icons': tile_icons.mdi()})

    async def view(self, request):
        return web.json_response(self.manager.icons.view(request.match_info['inbox']))

    async def choose(self, request):
        data = await request.json()
        return web.json_response(self.manager.icons.choose(request.match_info['inbox'], data.get('icons') if isinstance(data, dict) else None))

    async def build(self, request):
        inbox = request.match_info['inbox']
        outcome = self.manager.icons.apply(inbox)
        return web.json_response({**outcome, 'view': self.manager.icons.view(inbox)})

    async def everywhere(self, request):
        inbox = request.match_info['inbox']
        outcome = self.manager.icons.apply_everywhere(inbox)
        return web.json_response({**outcome, 'view': self.manager.icons.view(inbox)})
