"""One screen: its name, its settings, its screensaver, its own steps, its place in Home Assistant, and which one it
is."""
import logging

from aiohttp import web

import board_steps
import entity_settings
import i18n
import screen_saver
from core import alert_data, alert_service
from home_assistant.answers import Refused
from i18n import REQUEST_LANGUAGE, screen_t, t
from routes.editor import Controller

LOG = logging.getLogger('screen_manager')


class Screens(Controller):
    def routes(self):
        return [
            web.get('/api/screens/{inbox}/extras', self.extras),
            web.get('/api/screens/{inbox}/extras/events', self.extras_events),
            web.post('/api/screens/{inbox}/extras', self.set_extra),
            web.post('/api/screens/{inbox}/identify', self.identify),
            web.post('/api/screens/{inbox}/calibrate', self.calibrate),
            web.post('/api/screens/{inbox}/steps', self.steps_ask),
            web.post('/api/screens/{inbox}/steps/{step}', self.step_answer),
            web.get('/api/chips/{chip}/firmware', self.chip_firmware),
            web.delete('/api/screens/{inbox}', self.remove),
            web.post('/api/screens/{inbox}/allow-actions', self.allow),
            web.put('/api/screens/{inbox}/name', self.rename),
            web.put('/api/screens/{inbox}/settings', self.change_settings),
            web.put('/api/screens/{inbox}/screensaver', self.change_screensaver),
            web.put('/api/screens/{inbox}/lock', self.choose_lock),
            web.put('/api/screens/{inbox}/lock/code', self.set_lock_code),
            web.get('/api/screensaver/photos', self.browse_photos),
        ]

    async def allow(self, request):
        """Let a screen perform Home Assistant actions (app 0.4.73), the editor's notice for a screen whose taps Home
        Assistant ignored."""
        return web.json_response(await self.manager.allow_actions(request.match_info['inbox']))

    async def remove(self, request):
        """Remove a screen for good (app 0.2.112): out of Home Assistant, out of the ESPHome folder and out of
        this app. Everything the sidebar's own warning names before it asks."""
        return web.json_response(await self.manager.remove_screen(request.match_info['inbox']))

    async def rename(self, request):
        """Give a screen its own name in this app (app 0.4.2); an empty one gives Home Assistant's back."""
        data = await request.json()
        screen = self.manager.screen(request.match_info['inbox'])
        if screen is None or not screen.get('device_id'):
            raise ValueError(t('addon.errors.not_paired'))
        if not isinstance(data, dict) or not isinstance(data.get('name'), str):
            raise ValueError(t('addon.errors.pages.fields'))
        label = self.manager.labels.set(screen['device_id'], data['name'])
        self.manager.notify()
        return web.json_response({'name': label or screen['name']})

    async def change_settings(self, request):
        """Screen settings apply one change at a time, like the settings page on the screen (app 0.2.57)."""
        data = await request.json()
        try:
            view = await self.manager.change_settings(request.match_info['inbox'], data.get('settings') if isinstance(data, dict) else None)
        except Refused as error:
            raise ValueError(t('addon.errors.ha_refused_change', reason=error.detail or t('addon.errors.no_reason'))) from error
        except (ConnectionError, TimeoutError) as error:
            raise ValueError(t('addon.errors.ha_unreachable')) from error
        return web.json_response(view)

    async def change_screensaver(self, request):
        """The screensaver of one screen (app 0.4.48): the whole choice at once; the screen hears of it on the next pass."""
        data = await request.json()
        screen = self.manager.screen(request.match_info['inbox'])
        if screen is None or not screen.get('device_id'):
            raise ValueError(t('addon.errors.not_paired'))
        try:
            choice = self.manager.savers.set(screen['device_id'], data.get('screensaver') if isinstance(data, dict) else None)
        except ValueError as error:
            raise ValueError(t('addon.errors.pages.fields')) from error
        self.manager.ha.changed.set()
        self.manager.notify()
        return web.json_response({'screensaver': choice})

    async def choose_lock(self, request):
        """What asks the screen's code (docs/LOCK.md): the whole screen after standby, and pages by their ids."""
        data = await request.json()
        return web.json_response({'lock': self.manager.choose_lock(request.match_info['inbox'], data.get('lock') if isinstance(data, dict) else None)})

    async def set_lock_code(self, request):
        """A new code for the screen's lock, or none: {'code': '1234'} or {'code': null}. The answer says whether the
        screen has one, never which."""
        data = await request.json()
        if not isinstance(data, dict) or set(data) != {'code'}:
            raise ValueError(t('addon.errors.pages.fields'))
        return web.json_response({'lock': await self.manager.set_lock_code(request.match_info['inbox'], data['code'])})

    async def browse_photos(self, request):
        """One level of Home Assistant's media sources for the photos step's folder (app 0.4.89): the folders in it and
        how many photos it holds right there."""
        content_id = request.query.get('id', '')
        if content_id and not screen_saver.MEDIA_SOURCE.fullmatch(content_id):
            return web.json_response({'error': t('addon.errors.pages.fields')}, status=400)
        try:
            return web.json_response(await self.manager.photos.browse(content_id))
        except Exception as error:  # noqa: BLE001 - Home Assistant could not browse it
            LOG.info('Photos folder cannot be browsed (%s)', type(error).__name__)
            return web.json_response({'id': content_id, 'title': '', 'folders': [], 'photos': 0, 'failed': True})

    async def identify(self, request):
        """Identify (app 0.2.73): the screen shows a short card and blinks its backlight, so you know which one it is. The
        card speaks the language of the screen's firmware (app 0.2.90)."""
        screen = self.manager.alert_target(request.match_info['inbox'])
        token = i18n.SCREEN.set(i18n.screen_context(screen))
        try:
            data, _ = alert_data({'title': screen_t('addon.screen.identify.title', name=screen['name']),
                                  'subtitle': screen_t('addon.screen.identify.subtitle'), 'icon': 'bell-ring',
                                  'color': 'blue', 'button_text': screen_t('screen.alert.ok'), 'timeout': 8, 'flash': True})
        finally:
            i18n.SCREEN.reset(token)
        await self.manager.ha.call(alert_service(screen['node']), data)
        return web.json_response({'ok': True})

    async def calibrate(self, request):
        """Screen settings → Calibrate touch (app 0.2.117): the screen starts its calibration wizard, the same one it
        runs the first time it is switched on and the same one its own settings page starts. Nothing is measured here:
        the person has to stand in front of the glass and tap the five crosses."""
        screen = self.manager.screen(request.match_info['inbox'])
        if screen is None:
            raise ValueError(t('addon.errors.unknown_screen'))
        button = self.manager.calibrate_button(screen)
        if not button:
            raise ValueError(t('addon.errors.calibrate.no_wizard', name=screen['name']))
        if not screen.get('online'):
            raise ValueError(t('addon.errors.calibrate.offline', name=screen['name']))
        await self.manager.ha.call('button.press', {'entity_id': button})
        return web.json_response({'ok': True})

    async def steps_ask(self, request):
        """A screen's own steps (docs/BOARD_STEPS.md), asked of the screen now."""
        return web.json_response({'steps': await self.manager.ask_steps(request.match_info['inbox'])})

    async def step_answer(self, request):
        """A person's word for one step: {"answer": "later" | "done" | ""}."""
        body = await request.json()
        said = body.get('answer') if isinstance(body, dict) else None
        if not isinstance(said, str):
            raise ValueError(t('addon.errors.steps.request'))
        steps = self.manager.answer_step(request.match_info['inbox'], request.match_info['step'], said)
        self.manager.notify()
        return web.json_response({'steps': steps})

    async def chip_firmware(self, request):
        """Tessera's firmware for a board's second chip, for the browser to write to it (the kind chip_firmware)."""
        found = board_steps.chip_file(request.match_info['chip'])
        if found is None:
            raise web.HTTPNotFound()
        return web.Response(body=found[0], content_type='application/octet-stream',
                            headers={'Content-Disposition': f'attachment; filename="{found[1]}"', 'Cache-Control': 'no-cache'})

    # A board's extras under Screen settings (docs/SETTINGS.md, "A board's own settings"): for every screen, plugins or not.
    async def extras(self, request):
        return web.json_response(entity_settings.extras_for(self.manager, request.match_info['inbox'], REQUEST_LANGUAGE.get()))

    async def extras_events(self, request):
        language = REQUEST_LANGUAGE.get()
        return await entity_settings.stream(self.manager, request,
            lambda: entity_settings.extras_for(self.manager, request.match_info['inbox'], language))

    async def set_extra(self, request):
        data = await request.json()
        if not isinstance(data, dict):
            raise ValueError(t('addon.errors.extras.request'))
        return web.json_response(await entity_settings.set_extra(self.manager, request.match_info['inbox'], data.get('entity'),
                                                                 data.get('value')))
