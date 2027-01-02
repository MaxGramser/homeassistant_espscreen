"""Events in the editor: an alert, an alarm, a ring at the door, each tried from there, and the automations it makes
(docs/ALERTS.md, docs/DOORBELL.md)."""
import asyncio
import logging

from aiohttp import web

import alarm_screens
import automations
from core import alert_data, alert_service, BROADCAST_SHOW
from i18n import t
from routes.editor import Controller

LOG = logging.getLogger('screen_manager')


class Events(Controller):
    def routes(self):
        return [
            web.post('/api/alerts/test', self.test_alert),
            web.post('/api/doorbell/test', self.test_doorbell),
            web.get('/api/alarms', self.alarms),
            web.put('/api/alarms', self.change_alarm),
            web.get('/api/automations', self.automations),
            web.post('/api/automations', self.save_automation),
            web.delete('/api/automations/{id}', self.delete_automation),
        ]

    async def test_alert(self, request):
        """Alerts → Try it (app 0.2.73): one alert to one screen or to every screen, with the fields an automation sends."""
        body = await request.json()
        if not isinstance(body, dict):
            raise ValueError(t('addon.errors.alerts.invalid'))
        data = body.get('data') if isinstance(body.get('data'), dict) else {}
        if body.get('screen') == 'all':
            return web.json_response(await self.manager.broadcast(BROADCAST_SHOW, data))
        screen = self.manager.alert_target(str(body.get('screen', '')))
        service, unusable = alert_data(data)
        await self.manager.ha.call(alert_service(screen['node']), service)
        return web.json_response({'sent': 1, 'failed': 0, 'skipped': 0, 'unusable': unusable})

    async def alarms(self, request):
        """Events, Alarm: every alarm panel with what the screens do when it goes off (alarm_screens)."""
        return web.json_response(self.manager.alarm_screens.view(self.manager.ha.states))

    async def change_alarm(self, request):
        """Events, Alarm: one alarm's screens ("all" or ids), code length and where a screen goes after the code. Every screen gets its tiles again."""
        body = await request.json()
        if not isinstance(body, dict):
            raise ValueError(t('addon.errors.layout.invalid_setting', setting='alarm'))
        try:
            self.manager.alarm_screens.set(body.get('entity'), body.get('screens', alarm_screens.ALL), body.get('send_after', 'off'),
                                           body.get('after'), body.get('pages'))
        except ValueError as error:
            raise ValueError(t('addon.errors.layout.invalid_setting', setting=str(error))) from None
        self.manager.ha.changed.set()
        return web.json_response(self.manager.alarm_screens.view(self.manager.ha.states))

    async def test_doorbell(self, request):
        """Events, Doorbell, Try it: one ring to one screen or to every screen, as esp_screens_doorbell sends it."""
        body = await request.json()
        if not isinstance(body, dict):
            raise ValueError(t('addon.errors.alerts.invalid'))
        # The wizard's own fields as the automation it builds would send them, its screens by name too.
        data = dict(body.get('data')) if isinstance(body.get('data'), dict) else {}
        if body.get('screen') not in (None, '', 'all'):
            screen = self.manager.screen(str(body.get('screen')))
            if screen is None or not screen.get('node'):
                raise ValueError(t('addon.errors.unknown_screen'))
            data['screen'] = screen['node']
        return web.json_response(await self.manager.doorbell_show(data))

    async def automations(self, request):
        """Events: the automations this app put into Home Assistant (automations.py), for the wizard's list."""
        kind = request.query.get('kind') or None
        states = self.manager.ha.states
        fired = {}
        if kind is not None:
            # One made by hand ("Tessera: ...", an id not of ours) goes on the list of the events it fires (GitHub #501).
            by_hand = [item['id'] for item in automations.listed(states) if item['kind'] is None and item['id']]
            configs = await asyncio.gather(*(self.manager.ha.automation_config(automation_id) for automation_id in by_hand))
            fired = {automation_id: automations.events_of(config)
                     for automation_id, config in zip(by_hand, configs) if config is not None}
        return web.json_response({'automations': automations.listed(states, kind, fired)})

    async def save_automation(self, request):
        """Events, Add to Home Assistant: the wizard's automation into Home Assistant, a new one or one of ours again."""
        body = await request.json()
        if not isinstance(body, dict):
            raise ValueError(t('addon.errors.alerts.invalid'))
        kind = str(body.get('kind', ''))
        automation_id = body.get('id') or automations.new_id(kind)
        if automations.kind_of(automation_id) != kind:
            raise ValueError(t('addon.errors.automations.not_ours'))
        try:
            config = automations.checked(kind, body.get('config'))
        except ValueError as error:
            raise ValueError(t('addon.errors.automations.invalid', part=str(error))) from None
        await self.manager.ha.save_automation(automation_id, config)
        LOG.info('Events: automation %s saved in Home Assistant (%s)', automation_id, config['alias'])
        return web.json_response({'id': automation_id, 'path': f'/config/automation/edit/{automation_id}'})

    async def delete_automation(self, request):
        """Events: remove one of the automations this app put into Home Assistant, never another."""
        automation_id = request.match_info['id']
        if not automations.kind_of(automation_id):
            raise ValueError(t('addon.errors.automations.not_ours'))
        await self.manager.ha.delete_automation(automation_id)
        LOG.info('Events: automation %s removed from Home Assistant', automation_id)
        return web.json_response({'removed': automation_id})
