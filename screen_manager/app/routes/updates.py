"""A screen's firmware and its plugins brought up to date, one or all (docs/BUILDS.md)."""
from aiohttp import web

from i18n import t
from routes.editor import Controller


class Updates(Controller):
    def routes(self):
        return [
            web.post('/api/screens/{inbox}/update', self.one),
            web.post('/api/screens/{inbox}/update-everything', self.everything),
            web.post('/api/screens/{inbox}/plugins/{plugin}/back', self.plugin_back),
            web.post('/api/updates/run', self.all_screens),
            web.put('/api/updates', self.settings),
        ]

    async def one(self, request):
        data = await request.json() if request.can_read_body else {}
        return web.json_response(self.manager.updates.start(request.match_info['inbox'], data.get('host'), data.get('reinstall') is True))

    async def everything(self, request):
        """A screen's firmware update and its plugin updates in one build (Plugins.update_everything)."""
        data = await request.json() if request.can_read_body else {}
        result = await self.manager.plugins.update_everything(request.match_info['inbox'], data if isinstance(data, dict) else {})
        self.manager.notify()
        return web.json_response(result)

    async def plugin_back(self, request):
        """A plugin back to the version a screen ran before its last update (Plugins.go_back)."""
        result = self.manager.plugins.go_back(request.match_info['inbox'], request.match_info['plugin'])
        return web.json_response(result)

    async def all_screens(self, request):
        # `reinstall`: Reinstall all from dev, every screen again with the newest dev (dev channel only).
        data = await request.json() if request.can_read_body else {}
        return web.json_response({'started': self.manager.updates.start_all(isinstance(data, dict) and data.get('reinstall') is True)})

    async def settings(self, request):
        data = await request.json()
        if not isinstance(data, dict):
            raise ValueError(t('addon.errors.updates.automatic'))
        self.manager.updates.set_choices(**{key: data[key] for key in ('auto', 'hour') if key in data})
        return web.json_response(self.manager.updates.summary())
