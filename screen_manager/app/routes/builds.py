"""Where a build runs, and what it leaves behind (docs/BUILDS.md, "On a build server" and "Build files")."""
import asyncio

from aiohttp import web

import build_server
from i18n import t
from routes.editor import Controller


class Builds(Controller):
    def routes(self):
        return [
            web.get('/api/build-files', self.files),
            web.put('/api/build-files', self.settings),
            web.post('/api/build-files/clean', self.clean),
            web.post('/api/build-files/decline', self.decline),
            web.get('/api/build-server', self.server),
            web.post('/api/build-server/preview', self.preview_server),
            web.post('/api/build-server/pair', self.pair_server),
            web.put('/api/build-server', self.change_server),
            web.delete('/api/build-server', self.forget_server),
            web.get('/api/build-server/symbols/{name}', self.symbols),
        ]

    async def start(self, app):
        self.manager.build_server.start()
        # The sizes once when the app starts, off the loop; the first answers have none yet.
        self.measured = asyncio.get_running_loop().create_task(self.manager.build_files.measure())

    # ---- The build server (build_server/, docs/BUILDS.md "On a build server") ----
    def refused(self, error):
        return ValueError(t(f'addon.errors.build_server.{error.args[0]}'))

    async def server(self, request):
        return web.json_response(self.manager.build_server.view())

    async def preview_server(self, request):
        """The server at an address: its name, its ESPHome and its fingerprint, for the person to compare."""
        data = await request.json()
        if not isinstance(data, dict):
            raise ValueError(t('addon.errors.invalid_input'))
        try:
            return web.json_response(await self.manager.build_server.preview(data.get('host'), data.get('port')))
        except build_server.Refused as error:
            raise self.refused(error) from None

    async def pair_server(self, request):
        """Ask the previewed server to let this app in, with the one-time key a headless server prints."""
        data = await request.json()
        if not isinstance(data, dict):
            raise ValueError(t('addon.errors.invalid_input'))
        try:
            return web.json_response(await self.manager.build_server.pair(data.get('host'), data.get('port'), data.get('key')))
        except build_server.Refused as error:
            raise self.refused(error) from None

    async def change_server(self, request):
        """`enabled`: whether builds go to the server first. `symbols`: whether they come back with their debug
        information. One of the two."""
        data = await request.json()
        if isinstance(data, dict) and isinstance(data.get('symbols'), bool) and 'enabled' not in data:
            return web.json_response(self.manager.build_server.set_symbols(data['symbols']))
        if not isinstance(data, dict) or not isinstance(data.get('enabled'), bool):
            raise ValueError(t('addon.errors.invalid_input'))
        try:
            return web.json_response(self.manager.build_server.set_enabled(data['enabled']))
        except build_server.Refused as error:
            raise self.refused(error) from None

    async def symbols(self, request):
        """The ELF of a screen's last build on the server, to read a crash with elsewhere. It holds what the firmware
        holds, the Wi-Fi password and the screen's keys among it."""
        name = request.match_info['name']
        path = self.manager.build_server.symbols_of(name)
        if path is None:
            raise web.HTTPNotFound()
        return web.FileResponse(path, headers={'Content-Type': 'application/octet-stream', 'Cache-Control': 'no-store',
                                               'Content-Disposition': f'attachment; filename="{name}.elf"'})

    async def forget_server(self, request):
        return web.json_response(await self.manager.build_server.forget())

    async def files(self, request):
        if request.query.get('measure'):
            await self.manager.build_files.measure()
        return web.json_response(self.manager.build_files.view())

    async def settings(self, request):
        self.manager.build_files.set_auto((await request.json()).get('auto'))
        return web.json_response(self.manager.build_files.view())

    async def clean(self, request):
        data = await request.json()
        return web.json_response(await self.manager.build_files.clean(data.get('level') or 'folders'))

    async def decline(self, request):
        self.manager.build_files.decline()
        return web.json_response(self.manager.build_files.view())
