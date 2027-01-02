"""What this app asks Home Assistant to do: its actions, a message to a screen, an event, a state of our own, an
automation."""
import asyncio
import logging
from urllib.parse import quote

from aiohttp import ClientError, ClientTimeout

import ha_catalogue
import tile_icons
from core import encode, packets
from home_assistant.answers import ANSWER_TIMEOUT_SECONDS, Refused
from i18n import t

LOG = logging.getLogger('screen_manager')


class Actions:
    def boot_actions(self):
        # ESPHome actions that can answer (`esphome.<node>_screen_message` of firmware 0.2.49+), from Home
        # Assistant's own list; refreshed when a device registers its actions again.
        self.responses = set()
        self.services_changed = asyncio.Event()
        self.esphome_services = False
        # Every action Home Assistant describes (get_services), which the editor's choices per entity follow (app
        # 0.2.67); `services_rev` counts the refreshes. `targets` keeps Home Assistant's answer per entity, and
        # `target_lookup` stays None until it is known whether Home Assistant answers get_services_for_target (2025.12+).
        self.services, self.services_rev, self.targets, self.target_lookup = {}, 0, {}, None
        # The widest features a media player reported (media_library.FeatureMemory), set by the manager: what the
        # editor offers for a player at rest (GitHub #88).
        self.widen = None

    async def fetch_services(self):
        """Every action Home Assistant describes: which ESPHome actions answer (Home Assistant lists `response` for an
        action that can return one), and the descriptions the editor's choices per entity follow (app 0.2.67)."""
        services = await self.request('get_services') or {}
        esphome = services.get('esphome', {})
        self.responses = {f'esphome.{name}' for name, spec in esphome.items() if isinstance(spec, dict) and spec.get('response')}
        if isinstance(services, dict):
            self.services, self.services_rev, self.targets = services, self.services_rev + 1, {}
        try:
            language = self.language_of()
            names = await self.request('frontend/get_translations', language=language, category='services')
            if isinstance((names or {}).get('resources'), dict):
                self.service_names = {**names['resources'], **await self.selector_words(language)}
                self.service_names_by_language = {language: self.service_names}
            by_language = {}
            for code in dict.fromkeys((language, 'en')):
                words = {}
                for category in ('entity_component', 'entity'):
                    found = await self.request('frontend/get_translations', language=code, category=category)
                    if isinstance((found or {}).get('resources'), dict):
                        words.update(found['resources'])
                if words:
                    by_language[code] = words
            if by_language:
                self.words_by_language = by_language
            icons = {}
            for category in ('entity_component', 'entity'):
                found = await self.request('frontend/get_icons', category=category)
                if isinstance((found or {}).get('resources'), dict):
                    icons[category] = found['resources']
            if icons:
                tile_icons.use_ha_icons(icons)
        except (Refused, TimeoutError) as error:
            # The editor then shows the names services.yaml still carries, and tiles keep their raw states.
            LOG.info('No action names or state words from Home Assistant (%s)', type(error).__name__)

    async def refresh_services(self):
        """fetch_services for the connection loop: a list that cannot be read only means no answers are asked for."""
        try:
            await self.fetch_services()
        except (ConnectionError, TimeoutError, OSError, ValueError, TypeError, AttributeError) as error:
            LOG.warning('Reading the actions from Home Assistant failed (%s); screens are not asked for answers', type(error).__name__)
            self.responses = set()

    async def entity_actions(self, entity_id):
        """The actions Home Assistant offers for one entity, or None while that is unknown (no action list yet, or no
        state). Home Assistant 2025.12+ answers get_services_for_target itself; an older one gets the same answer from the
        action descriptions."""
        state = self.states.get(entity_id)
        if state is None or not self.services:
            return None
        attributes = state.get('attributes') or {}
        # A media player at rest offers what it did while it played (GitHub #88): Home Assistant lists the actions of
        # the features it reports now, so the ones it reported before come from the action descriptions.
        wide = self.widen(entity_id, state) if self.widen else state
        widened = wide is not state
        key = (self.services_rev, id(self.registry), attributes.get('supported_features'), attributes.get('device_class'),
               (wide.get('attributes') or {}).get('supported_features'))
        cached = self.targets.get(entity_id)
        if cached and cached[0] == key:
            return cached[1]
        actions = None
        if self.target_lookup is not False:
            try:
                answer = await self.request('get_services_for_target', target={'entity_id': [entity_id]}, expand_group=False)
                if isinstance(answer, list):
                    actions, self.target_lookup = frozenset(answer), True
            except Refused as error:
                if 'unknown command' in (error.detail or '').lower():
                    self.target_lookup = False
            except (ConnectionError, TimeoutError):
                pass
        if actions is None:
            actions = frozenset(ha_catalogue.local_actions(self.services, entity_id, attributes, self.platform_of(entity_id)))
        if widened:
            actions = actions | frozenset(ha_catalogue.local_actions(self.services, entity_id, wide.get('attributes') or {}, self.platform_of(entity_id)))
        self.targets[entity_id] = (key, actions)
        return actions

    async def send(self, inbox, message, action=None, respond=False):
        """One message to a screen: as one ESPHome action call (firmware 0.2.33+), else as text chunks.

        `respond`: wait for the screen's answer (firmware 0.2.49+), at most ANSWER_TIMEOUT_SECONDS, and return it
        (`status`, `rev`), or None when the answer carries nothing usable."""
        if action:
            domain, service = action.split('.', 1)
            data = {'domain': domain, 'service': service, 'service_data': {'message': encode(message)}}
            if not respond:
                await self.request('call_service', **data)
                return None
            result = await asyncio.wait_for(self.request('call_service', **data, return_response=True), ANSWER_TIMEOUT_SECONDS)
            response = (result or {}).get('response') if isinstance(result, dict) else None
            return response if isinstance(response, dict) else None
        for packet in packets(message):
            await self.request('call_service', domain='text', service='set_value',
                               service_data={'entity_id': inbox, 'value': packet})

    async def call(self, action, data):
        """One Home Assistant action, such as a screen's esphome.<node>_show_alert."""
        domain, service = action.split('.', 1)
        await self.request('call_service', domain=domain, service=service, service_data=data)

    async def call_service(self, domain, service, data):
        """One Home Assistant action by its domain and name, without an answer (media_player.play_media)."""
        await self.request('call_service', domain=domain, service=service, service_data=data)

    async def call_answer(self, domain, service, data):
        """One Home Assistant action that answers (media_player.browse_media): its response, per entity."""
        result = await self.request('call_service', domain=domain, service=service, service_data=data, return_response=True)
        return (result or {}).get('response') if isinstance(result, dict) else None

    async def fire(self, event_type, data):
        """One Home Assistant event of our own, such as the answer to a tile event."""
        await self.request('fire_event', event_type=event_type, event_data=data)

    async def set_state(self, entity_id, state, attributes):
        """A state this app publishes itself (the layout sensors). Home Assistant's websocket has no
        command for that, so this goes over the REST API with the same token."""
        async with self.session.post(f'{self.base}/states/{entity_id}',
                                     headers={'Authorization': 'Bearer ' + self.token},
                                     json={'state': state, 'attributes': attributes}) as response:
            response.raise_for_status()

    # ----- Automations and scripts, over REST as Home Assistant's own editor does (homeassistant/components/config/view.py):
    # it writes their file and reloads them. Only an administrator may; the add-on's token is one.

    def _config(self, kind, key):
        return {'url': f'{self.base}/config/{kind}/config/{key}', 'headers': {'Authorization': 'Bearer ' + self.token}}

    async def write_config(self, kind, key, config):
        """Save one automation or script (`kind`): None when it is saved, else why Home Assistant refused it. Refused when this
        app may not."""
        async with self.session.post(**self._config(kind, key), json=config, timeout=ClientTimeout(total=60)) as response:
            if response.status in (401, 403):
                raise Refused(t('addon.errors.automations.not_allowed'))
            if response.status == 400:
                answer = await response.json(content_type=None)
                return str((answer or {}).get('message', ''))[:200] or '400'
            response.raise_for_status()
        return None

    async def saved_config(self, kind, key):
        """The config of one automation or script as Home Assistant's own editor reads it, or None when it cannot be read (one
        in a package, or no administrator token)."""
        try:
            async with self.session.get(**self._config(kind, key), timeout=ClientTimeout(total=15)) as response:
                if response.status != 200:
                    return None
                answer = await response.json(content_type=None)
                return answer if isinstance(answer, dict) else None
        except (ClientError, asyncio.TimeoutError):
            return None

    async def delete_config(self, kind, key):
        """Remove one automation or script."""
        async with self.session.delete(**self._config(kind, key), timeout=ClientTimeout(total=60)) as response:
            if response.status in (401, 403):
                raise Refused(t('addon.errors.automations.not_allowed'))
            # One that is gone already answers 400, "Resource not found" (homeassistant/components/config/view.py).
            if response.status not in (400, 404):
                response.raise_for_status()

    async def save_automation(self, automation_id, config):
        """Save one automation (automations.py)."""
        if reason := await self.write_config('automation', automation_id, config):
            raise ValueError(t('addon.errors.automations.refused', reason=reason))

    async def automation_config(self, automation_id):
        return await self.saved_config('automation', automation_id)

    async def scene_config(self, entity):
        """What a scene made in Home Assistant does to each entity, None for any other: an integration's scene has no `id`
        in its state, and its bridge keeps what it does to itself."""
        key = (self.states.get(entity, {}).get('attributes') or {}).get('id')
        return await self.saved_config('scene', quote(str(key), safe='')) if key else None

    async def delete_automation(self, automation_id):
        await self.delete_config('automation', automation_id)

    async def script_configs(self, scripts):
        """What is inside these scripts now: {entity: its config, or None for one that cannot be read}. Home Assistant keeps a script
        under its unique id; its entity may have another name since."""
        keys = {one['entity_id']: one.get('unique_id') for one in self.registry if one.get('platform') == 'script'}
        scripts = sorted(scripts)
        return dict(zip(scripts, await asyncio.gather(*(self.saved_config('script', keys.get(script) or script.split('.', 1)[1]) for script in scripts))))

    async def remove_state(self, entity_id):
        """A state this app published itself (a screen's layout sensor), gone with the screen it described."""
        async with self.session.delete(f'{self.base}/states/{entity_id}',
                                       headers={'Authorization': 'Bearer ' + self.token}) as response:
            return response.status < 300
