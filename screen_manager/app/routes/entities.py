"""What Home Assistant knows of an entity: what it can do, what it says now, and the facts a first layout starts
from."""
import asyncio
import logging

from aiohttp import web

import catalogue
import durations
import ha_catalogue
import header_bar
import history_card
import home_facts
import i18n
import light_effects
import light_groups
import media_library
from core import entity_id, media_extras, state_message, state_word
from i18n import REQUEST_LANGUAGE, t
from routes.editor import Controller

LOG = logging.getLogger('screen_manager')


class Entities(Controller):
    def __init__(self, editor):
        super().__init__(editor)
        self.history_slots = asyncio.Semaphore(3)

    def routes(self):
        return [
            web.get('/api/capabilities', self.capabilities),
            web.get('/api/home-facts', self.home_facts),
            web.get('/api/states', self.states),
            web.get('/api/history-preview', self.history),
            web.get('/api/camera-controls/{entity}', self.camera_controls),
            web.get('/api/entity-actions', self.actions),
            web.get('/api/light-choices', self.light_choices),
            web.get('/api/entity-subtitle', self.subtitle),
            web.get('/api/display-precision', self.display_precision),
            web.put('/api/display-precision', self.display_precision),
        ]

    async def home_facts(self, request):
        """The facts of Home Assistant's registries a first layout reads (home_facts.py, docs/AUTO_LAYOUT.md): every
        tile entity's area, device, category, class and group, the areas and floors in Home Assistant's order, and which
        entities belong to the screens themselves."""
        ha = self.manager.ha
        screens = {screen.get('device_id') for screen in self.manager.screens() if screen.get('device_id')}
        return web.json_response(home_facts.facts(getattr(ha, 'registry', []), getattr(ha, 'states', {}), getattr(ha, 'devices', []),
                                                  getattr(ha, 'areas', []), getattr(ha, 'floors', []), screens))

    async def capabilities(self, request):
        """What Home Assistant says each entity can do, for the tile settings (app 0.2.67). Unknown is null: the editor
        then offers what it always offered."""
        entities = list(dict.fromkeys(request.query.getall('entity', [])))[:40]
        lookup = getattr(self.manager.ha, 'capabilities', None)
        async def one(entity):
            try:
                found = await lookup(entity) if lookup else None
                # What a control needs of the entity's device (a vacuum's map, its routines) the app finds there itself.
                if isinstance(found, dict) and isinstance(found.get('controls'), list):
                    domain = entity.split('.', 1)[0]
                    found['controls'] = [key for key in found['controls'] if catalogue.device_holds(domain, key, entity, self.manager.device_has)]
                return found
            except Exception as error:
                LOG.info('No capabilities for %s (%s)', entity, type(error).__name__)
                return None
        found = await asyncio.gather(*(one(entity) for entity in entities))
        return web.json_response({'capabilities': dict(zip(entities, found))})

    async def actions(self, request):
        """Perform action (app 0.2.67): the actions Home Assistant offers for one entity, with its names and the fields it
        offers for that entity. Null while Home Assistant can't say."""
        entity = request.query.get('entity', '')
        ha = self.manager.ha
        actions = await ha.entity_actions(entity) if entity_id(entity) and hasattr(ha, 'entity_actions') else None
        if actions is None:
            return web.json_response({'actions': None})
        # Home Assistant's names in the editor's own language (app 0.2.90).
        names = await ha.service_names_in(REQUEST_LANGUAGE.get()) if hasattr(ha, 'service_names_in') else getattr(ha, 'service_names', {})
        return web.json_response({'actions': ha_catalogue.action_choices(entity, actions, ha.states.get(entity), ha.services,
                                                                         names, ha.platform_of(entity))})

    async def light_choices(self, request):
        """A light's presets (docs/LIGHT_PRESETS.md): the effects and the settings of its device (light_effects.choices)
        a preset may set, with every choice of each."""
        entity = request.query.get('entity', '')
        if not entity.startswith('light.') or entity not in self.manager.ha.states:
            return web.json_response({'effects': [], 'rows': []})
        return web.json_response(light_effects.choices(entity, self.manager.device_entries(entity), self.manager.ha.states, self.manager.registry_index(),
                                                       getattr(self.manager.ha, 'state_words', None), self.manager.device_name_of(entity)))

    async def subtitle(self, request):
        """The second line of a tile (app 0.2.105): the values of one entity it may say. The list is Home Assistant's
        own - the attributes its frontend translations name - in the editor's language, so nothing here is a list we
        keep. An entity Home Assistant names no attribute of answers an empty list, and the editor then offers only
        the line the screen works out itself, nothing at all, or words of your own."""
        entity = request.query.get('entity', '')
        ha = self.manager.ha
        if not entity_id(entity):
            return web.json_response({'values': []})
        language = REQUEST_LANGUAGE.get()
        words = getattr(ha, 'words_by_language', {}) or {}
        named = words.get(language) or words.get('en') or words.get('*') or ha.state_words or {}
        return web.json_response({'values': ha_catalogue.subtitle_attributes(entity, ha.states.get(entity), named)})

    async def display_precision(self, request):
        """A sensor's display precision (Home Assistant's entity setting, app dev): GET reads it, PUT {entity, precision}
        sets it in Home Assistant, precision 0-6 or null for Default. The value on every tile, meter and top bar item of
        the sensor follows Home Assistant's setting, as on its own dashboards."""
        data = await request.json() if request.method == 'PUT' else dict(request.query)
        entity = data.get('entity', '') if isinstance(data, dict) else ''
        ha = self.manager.ha
        if not entity_id(entity) or not entity.startswith('sensor.') or not hasattr(ha, 'display_precision'):
            raise ValueError(t('addon.errors.layout.invalid_setting', setting='entity'))
        # Home Assistant's dialog labels each choice with the state as it is now, unrounded: it travels with the answer.
        now = lambda answer: {**answer, 'state': (ha.states.get(entity) or {}).get('state')}
        if request.method == 'GET':
            return web.json_response(now(ha.display_precision(entity)))
        precision = data.get('precision')
        if precision is not None and (type(precision) is not int or not 0 <= precision <= 6):
            raise ValueError(t('addon.errors.layout.invalid_setting', setting='precision'))
        if not ha.display_precision(entity)['editable']:
            raise ValueError(t('addon.errors.display_precision_unregistered'))
        return web.json_response(now(await ha.set_display_precision(entity, precision)))

    async def states(self, request):
        """Live values for the editor's mockup (app 0.2.73): the state, Home Assistant's word and the attributes a
        card shows, for the tiles on the page, saved or not. At most sixty entities per request."""
        index = self.manager.registry_index()
        result = {}
        for eid in request.query.getall('entity', [])[:60]:
            if not isinstance(eid, str) or eid not in self.manager.ha.states:
                continue
            state = self.manager.ha.states.get(eid, {})
            entry = index.get(eid)
            message = state_message(0, {'entity': eid, 'name': ''}, self.manager.ha.states,
                                    precision=header_bar.precision_of(entry) if eid.startswith('sensor.') else None,
                                    units=getattr(self.manager.ha, 'units', None))
            attributes = dict(message['a'])
            # A light group's lamps (light_groups.lamp_ids): the editor reads its presets lamp by lamp, as the screen does.
            if eid.startswith('light.'):
                members = light_groups.lamp_ids(eid, self.manager.ha.states)
                if members:
                    attributes['entity_id'] = list(members)
            if eid.startswith('media_player.'):
                # What the player reported at its widest (GitHub #88): the editor draws a player at rest with its keys.
                attributes['supported_features'] = self.manager.players.widest(eid, state.get('attributes'))
                # The speakers a favourite may play on (app 0.4.42).
                sources = state.get('attributes', {}).get('source_list')
                if isinstance(sources, list):
                    attributes['source_list'] = [str(s) for s in sources if isinstance(s, str)][:media_library.SOURCES]
                # The speakers of its menu (speakers.py): what a favourite may play on, a Sonos for Spotify included.
                attributes['speakers'] = [row['name'] for row in self.manager.speaker_menu(eid)['rows']]
                for key in ('media_title', 'media_artist', 'media_album_name', 'media_duration', 'media_position'):
                    value = state.get('attributes', {}).get(key)
                    if isinstance(value, (str, int, float)):
                        attributes[key] = value
                attributes['artwork_mark'] = (media_extras(state.get('attributes', {})) or {}).get('pic', '')
            # A sensor's state class (editor only, never to a screen): a counter (total, total_increasing) starts as a
            # value, anything else that is a number as a meter (web/src/model/sensor-look.ts).
            if eid.startswith('sensor.') and isinstance(state.get('attributes', {}).get('state_class'), str):
                attributes['state_class'] = state['attributes']['state_class']
            if eid.startswith('automation.') and isinstance(state.get('attributes', {}).get('current'), int):
                # How many runs go on right now: a tile set to run its actions is coloured while they do.
                attributes['current'] = state['attributes']['current']
            # A duration in hours and minutes as the screens write it (durations.py), else Home Assistant's word.
            word = (durations.text(message['state'], (state.get('attributes') or {}).get('unit_of_measurement'), i18n.screen_language())
                    if eid.startswith('sensor.') and durations.is_duration(state.get('attributes')) else None)
            result[eid] = {'state': message['state'], 'a': attributes,
                           'word': word or state_word(eid, state.get('state'), state.get('attributes'), entry, getattr(self.manager.ha, 'state_words', None)),
                           # A tile's second line set to one of its values, written as the screen gets it (ha_catalogue).
                           'sub': ha_catalogue.subtitle_lines(eid, state, getattr(self.manager.ha, 'units', None), entry,
                                                              getattr(self.manager.ha, 'state_words', None))}
        return web.json_response({'states': result})

    async def history(self, request):
        """Read-only recorder data, sharing the screen detail-card cache."""
        entity = request.query.get('entity', '')
        try: hours = int(request.query.get('hours', '24'))
        except ValueError: hours = 0
        if (entity not in self.manager.ha.states or not entity.startswith('sensor.') or
                hours not in history_card.RANGES or history_card.kind(entity, self.manager.ha.states[entity]) != 'line'):
            return web.json_response({'history': None})
        async with self.history_slots:
            return web.json_response({'history': await self.manager.card_history(entity, hours, 'line')})

    # A camera's controls (camera_card.py): what the editor's section offers for one camera, each role as recognised on
    # its device and the entities of that device it may name instead.
    async def camera_controls(self, request):
        entity = request.match_info['entity']
        if not entity.startswith('camera.') or entity not in self.manager.ha.states:
            raise web.HTTPNotFound()
        return web.json_response(self.manager.camera_offer(entity))
