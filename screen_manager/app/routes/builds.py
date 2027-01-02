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
            web.get('/api/build-servers', self.servers),
            web.put('/api/build-servers', self.change),
            web.post('/api/build-servers/preview', self.preview_server),
            web.post('/api/build-servers/pair', self.pair_server),
            web.get('/api/build-servers/symbols/{name}', self.symbols),
            web.put('/api/build-servers/{server}', self.change_server),
            web.delete('/api/build-servers/{server}', self.forget_server),
        ]

    async def start(self, app):
        self.manager.build_servers.start()
        # The sizes once when the app starts, off the loop; the first answers have none yet.
        self.measured = asyncio.get_running_loop().create_task(self.manager.build_files.measure())

    # ---- The build servers (build_server/, docs/BUILDS.md "On a build server") ----
    def refused(self, error):
        return ValueError(t(f'addon.errors.build_server.{error.args[0]}'))

    async def servers(self, request):
        return web.json_response(self.manager.build_servers.view())

    async def preview_server(self, request):
        """The server at an address: its name, its ESPHome and its fingerprint, for the person to compare."""
        data = await request.json()
        if not isinstance(data, dict):
            raise ValueError(t('addon.errors.invalid_input'))
        try:
            return web.json_response(await self.manager.build_servers.preview(data.get('host'), data.get('port')))
        except build_server.Refused as error:
            raise self.refused(error) from None

    async def pair_server(self, request):
        """Ask the previewed server to let this app in, with the one-time key a headless server prints."""
        data = await request.json()
        if not isinstance(data, dict):
            raise ValueError(t('addon.errors.invalid_input'))
        try:
            return web.json_response(await self.manager.build_servers.pair(data.get('host'), data.get('port'), data.get('key')))
        except build_server.Refused as error:
            raise self.refused(error) from None

    async def change_server(self, request):
        """`enabled`: whether builds go to this server."""
        data = await request.json()
        if not isinstance(data, dict) or not isinstance(data.get('enabled'), bool):
            raise ValueError(t('addon.errors.invalid_input'))
        try:
            return web.json_response(self.manager.build_servers.set_enabled(request.match_info['server'], data['enabled']))
        except build_server.Refused as error:
            raise self.refused(error) from None

    async def change(self, request):
        """What is set of them together, one at a time. `order`: the servers' ids, the one that builds first at the head.
        `here`: whether this machine builds when no server can. `symbols`: whether builds come back with their debug
        information."""
        data, servers = await request.json(), self.manager.build_servers
        data = data if isinstance(data, dict) else {}
        try:
            if isinstance(data.get('order'), list) and all(isinstance(number, str) for number in data['order']):
                return web.json_response(servers.set_order(data['order']))
            if isinstance(data.get('here'), bool):
                return web.json_response(servers.set_here(data['here']))
            if isinstance(data.get('symbols'), bool):
                return web.json_response(servers.set_symbols(data['symbols']))
        except build_server.Refused as error:
            raise self.refused(error) from None
        raise ValueError(t('addon.errors.invalid_input'))

    async def symbols(self, request):
        """The ELF of a screen's last build on a server, to read a crash with elsewhere. It holds what the firmware
        holds, the Wi-Fi password and the screen's keys among it."""
        name = request.match_info['name']
        path = self.manager.build_servers.symbols_of(name)
        if path is None:
            raise web.HTTPNotFound()
        return web.FileResponse(path, headers={'Content-Type': 'application/octet-stream', 'Cache-Control': 'no-store',
                                               'Content-Disposition': f'attachment; filename="{name}.elf"'})

    async def forget_server(self, request):
        try:
            return web.json_response(await self.manager.build_servers.forget(request.match_info['server']))
        except build_server.Refused as error:
            raise self.refused(error) from None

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
