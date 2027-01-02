"""New screen and Firmware & USB: a screen's profile, its builds and what they leave to download (docs/EASY_SETUP.md,
docs/BUILDS.md)."""
import logging

from aiohttp import web

import core
import screen_rooms
from core import SHAPES, name_clash
from i18n import t
from page_layout import LayoutError
from prebuilt_variants import editions
from routes.editor import Controller

LOG = logging.getLogger('screen_manager')


class Firmware(Controller):
    def routes(self):
        return [
            web.get('/api/firmware', self.status),
            web.post('/api/firmware/jobs', self.start_build),
            web.get('/api/firmware/builds/{build}/log', self.build_log),
            web.post('/api/firmware/builds/{build}/cancel', self.cancel_build),
            web.get('/api/firmware/logs', self.logs),
            web.get('/api/firmware/logs/{key}', self.log_file),
            web.get('/api/firmware/profiles/{file}/override', self.override),
            web.put('/api/firmware/profiles/{file}/override', self.save_override),
            web.get('/api/firmware/profiles/{file}/download', self.download),
            web.get('/api/firmware/profiles/{file}/files', self.files),
            web.post('/api/firmware/profiles/{file}/flashed', self.flashed),
            web.get('/api/boards/known', self.board_known),
            web.get('/api/boards/{board}/prebuilt', self.prebuilt),
            web.post('/api/boards/replace', self.board_replace),
            web.delete('/api/firmware/profiles/{file}', self.forget),
            web.post('/api/firmware/profiles', self.create),
            web.put('/api/firmware/wifi', self.wifi),
        ]

    async def status(self, request):
        # New screen asks what is taken while the name is typed, so a clash is said before anything is written. The build
        # line itself goes with the live inventory (`line`); this answer has the log of each build that runs, by its id.
        status = self.manager.firmware.status()
        # A profile of a paired screen carries the address its Update goes to (updates.resolve: the screen's IP address,
        # else the one kept from before), so Firmware & USB fills it in; none when two screens claim the profile.
        profiles, addresses = self.manager.firmware.profile_names(), {}
        for screen in self.manager.screens():
            profile, host = self.manager.updates.resolve(screen, profiles)
            if profile:
                addresses.setdefault(profile, []).append(host)
        for profile in status['profiles']:
            matches = addresses.get(profile['file'], [])
            if len(matches) == 1 and matches[0]:
                profile['host'] = matches[0]
        return web.json_response({**status, 'logs': self.manager.build_queue.logs(), 'taken': self.manager.taken_names(),
                                  'areas': screen_rooms.listed(getattr(self.manager.ha, 'areas', []), getattr(self.manager.ha, 'floors', []))})

    async def start_build(self, request):
        """Firmware & USB and the YAML check: one ESPHome action, which waits its turn in the build line. The answer is
        that build (BuildQueue.view), followed by its `id` in the firmware answer's `builds`."""
        data = await request.json()
        self.manager.preflight_profile(data)
        return web.json_response(self.manager.build_queue.view(self.manager.build_queue.attended(data)))

    async def build_log(self, request):
        """The log of one build of the line, also after the next one started (BuildQueue.log)."""
        try:
            number = int(request.match_info['build'])
        except ValueError:
            raise ValueError(t('addon.errors.firmware.build_gone')) from None
        return web.json_response(self.manager.build_queue.log(number))

    async def cancel_build(self, request):
        """A person cancels a build of the line, waiting or running (BuildQueue.cancel, GitHub #499): the answer is that
        build; it ends `cancelled` and the next one starts."""
        try:
            number = int(request.match_info['build'])
        except ValueError:
            raise ValueError(t('addon.errors.firmware.build_gone')) from None
        return web.json_response(self.manager.build_queue.view(self.manager.build_queue.cancel(number)))

    async def logs(self, request):
        """Every build log kept on disk, newest first (build_logs.py): what each build was and how it ended."""
        return web.json_response({'logs': self.manager.build_logs.listed()})

    async def log_file(self, request):
        """One kept build log as a file to save (build_logs.py)."""
        path = self.manager.build_logs.path(request.match_info['key'])
        return web.Response(body=path.read_bytes(), content_type='text/plain', charset='utf-8',
                            headers={'Content-Disposition': f'attachment; filename="{path.name}"', 'Cache-Control': 'no-store'})

    async def override(self, request):
        return web.json_response(self.manager.firmware.override(request.match_info['file']))

    async def save_override(self, request):
        data = await request.json()
        if not isinstance(data, dict):
            raise ValueError(t('addon.errors.firmware.override_invalid'))
        return web.json_response(self.manager.firmware.save_override(request.match_info['file'], data.get('content')))

    async def create(self, request):
        # Profile, missing wifi secrets and (with a USB port or the download) the build and flash in one request; the
        # screen speaks the language of Settings -> Language & region from its first build (app 0.2.90).
        data = await request.json()
        if isinstance(data, dict):
            data['language'] = self.manager.region.language()
            clash = name_clash(data.get('name'), data.get('friendly_name'), self.manager.taken_names())
            if clash:
                raise ValueError(clash)
        # What the wizard's Plugins step kept ticked of the plugins suggested for the board goes into the first build.
        chosen = data.pop('plugins', None) if isinstance(data, dict) else None
        area = data.pop('area', None) if isinstance(data, dict) else None

        # The quick start (docs/PREBUILT.md): the firmware GitHub made ahead, with the plugins that are in it.
        ready_made = await self.ready_made(data) if isinstance(data, dict) and data.get('prebuilt') is True else None
        if ready_made is not None:
            chosen = {'add': [plugin['id'] for plugin in ready_made]}

        def prepared(made):
            self.manager.rooms.ask(data['name'], area)
            self.manager.starts.ask(data['name'], data.get('board'))
            if isinstance(chosen, dict) and core.plugins_enabled():
                try:
                    self.manager.plugins.start_with(made['file'], data['name'], data.get('board'), chosen,
                                                         ready_made)
                except Exception as error:  # noqa: BLE001 - the screen is made without them; its card suggests them again
                    LOG.warning('The plugins chosen for %s did not go into its first build: %s', made['file'], error)
        return web.json_response(self.manager.firmware.install(data, prepared=prepared))

    async def ready_made(self, data):
        """The plugins in the prebuilt firmware New screen asks for, `edition` its other edition; ValueError when it
        cannot be had."""
        board, edition = data.get('board'), data.get('edition')
        found = await self.manager.firmware.prebuilt.of(board, data['language'], data.get('choices'), data.get('chip_revision'), edition)
        state = found['state']
        if state == 'ready' and edition and not self.manager.plugins.shown_for_board(board, editions(SHAPES[board])[edition]):
            state = 'missing'
        if state != 'ready':
            raise ValueError(t(f'addon.errors.firmware.prebuilt.{"missing" if state == "off" else state}'))
        return found['plugins']

    async def prebuilt(self, request):
        """New screen's question how the firmware is made: whether GitHub has it ready for this board, with the parts
        the query names (`?PANEL=DX`), and language. `editions`: the board's others, each with how far it is and the plugins
        it adds to the standard one."""
        ahead, board, picked = self.manager.firmware.prebuilt, request.match_info['board'], dict(request.query)
        language = self.manager.region.language()
        offer = await ahead.of(board, language, picked)
        others = []
        for edition, plugins in editions(SHAPES[board]).items() if offer['state'] != 'off' else ():
            adds = self.manager.plugins.shown_for_board(board, plugins)
            if adds:
                found = await ahead.of(board, language, picked, edition=edition)
                others.append({'id': edition, 'state': found['state'], 'size': found.get('size'), 'adds': adds})
        return web.json_response({**offer, 'editions': others})

    async def wifi(self, request):
        """New screen → Wi-Fi: another network or password in ESPHome's secrets.yaml (app 0.4.32), for a screen that did
        not come online. Every screen builds with these two lines, so each takes them at its next update."""
        data = await request.json()
        if not isinstance(data, dict):
            raise ValueError(t('addon.errors.firmware.wifi_needed'))
        self.manager.firmware.change_wifi(data)
        return web.json_response(self.manager.firmware.wifi_status())

    async def download(self, request):
        """New screen and Firmware & USB → Download: the factory image this app just built, for ESPHome Web on
        the owner's own computer. Like the profile it came from, it holds the Wi-Fi password and the screen's keys."""
        path, name = self.manager.firmware.image(request.match_info['file'])
        return web.FileResponse(path, headers={'Content-Type': 'application/octet-stream',
                                               'Content-Disposition': f'attachment; filename="{name}"'})

    async def files(self, request):
        """A screen's menu → Download screen files: its YAML, Override YAML and the secrets they use, as a zip, to
        build the screen with ESPHome on your own computer."""
        body, name = self.manager.firmware.files(request.match_info['file'])
        return web.Response(body=body, content_type='application/zip', headers={'Content-Disposition': f'attachment; filename="{name}"'})

    async def forget(self, request):
        """A screen that never got its firmware (GitHub #114, app 0.4.32): New screen wrote its profile, the build was
        cancelled or failed, and the sidebar kept it waiting. Only such a profile goes, one no paired screen builds from;
        a paired screen leaves through its own Remove, which takes it out of Home Assistant too."""
        file = request.match_info['file']
        waiting = {p['file'] for p in self.manager.pending_profiles(self.manager.screens(), self.manager.firmware.profile_names())}
        if file not in waiting:
            raise LayoutError(t('addon.errors.firmware.profile_missing'))
        return web.json_response({'removed': await self.manager.firmware.delete_profile(file)})

    async def flashed(self, request):
        """New screen and Firmware & USB → This computer (browser): the page wrote the image it downloaded onto a
        screen over Web Serial, so the screen list nudges pairing as for one flashed from Home Assistant's own USB port."""
        return web.json_response(self.manager.firmware.flashed(request.match_info['file']))

    async def board_known(self, request):
        """New screen → This computer, once esptool read the chip (app 0.4.96): whether Home Assistant already has a
        device with this MAC, and as what, so the wizard can offer to install that screen again or to replace it
        instead of building a screen Home Assistant will never add. The registry is read again first: the device may
        have changed since this app last saw it (a pairing a minute ago)."""
        await self.manager.ha.registries()
        return web.json_response(self.manager.known_board(request.query.get('mac')) or {'known': False})

    async def board_replace(self, request):
        """The wizard's choice to replace the known screen (board_known) with the one it just wrote: the old device
        leaves Home Assistant, and the new screen pairs."""
        data = await request.json()
        if not isinstance(data, dict):
            raise LayoutError(t('addon.errors.invalid_input'))
        return web.json_response(await self.manager.replace_known_board(data.get('mac'), data.get('by')))
