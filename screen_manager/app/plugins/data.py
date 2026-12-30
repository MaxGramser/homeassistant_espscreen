"""What a plugin's tile and its step of the screensaver show: its fetches, and the entities a person chose for it
(plugin_fetch.py)."""
import asyncio
import json
import logging
import math
import time
from copy import deepcopy

import button as button_tile
import core
import page_delivery
import plugin_fetch
import plugin_manifest as pm
import tile_icons
from i18n import t
from plugins.known import glyph
from plugins.sizes import ENVELOPE, fitted_data, json_size, LIST_STEPS, shared, X_BUDGET

LOG = logging.getLogger('plugins')

# How long the answer to what a person typed in a searched list stays (0.12): the next search asks again anyway.
SEARCH_EVERY = 600
SENTENCE_BYTES = 240   # an entity option's `texts` (0.40): nine in ten of a printer's own fault texts are shorter
LOOP_SECONDS = 15


class Data:
    def values_of(self, entry, tile, options):
        """A tile's options with the manifest's defaults, plus the plugin's inputs for every screen."""
        chosen = {o['id']: o['default'] for o in tile['options'] if 'default' in o}
        for key, value in (options or {}).items():
            spec = next((o for o in tile['options'] if o['id'] == key), None)
            if spec is None:
                continue
            try:
                chosen[key] = pm.option_value(spec, value)
            except pm.ManifestError:
                continue
        return chosen

    @staticmethod
    def asks(fetch, chosen, read=None):
        """The questions of one tile's fetch: [(values, pick)], the tile's options as words (plugin_fetch.word_of). One,
        or for a fetch with `each` (0.12) one per value of that list option, in its order, with the option's place
        holding that one value and `pick` its {value, label}; none while the list is empty. `read`: the attributes of
        the chosen entities the fetch uses (0.27, entity_values), under "option.attribute"."""
        words = {**plugin_fetch.words_of(chosen), **(read or {})}
        each = fetch.get('each')
        if not each:
            return [(words, None)]
        out = []
        for item in (chosen.get(each) if isinstance(chosen.get(each), list) else [])[:pm.MAX_MULTIPLE]:
            pick = item if isinstance(item, dict) else {'value': str(item), 'label': str(item)}
            out.append(({**words, each: str(pick.get('value', ''))}, pick))
        return out

    def entity_values(self, fetch, chosen):
        """What a fetch reads of the entities a person chose for the tile (0.27, `{place.latitude}`): {"option.attribute":
        the value of Home Assistant's state}, `state` being its state. Left out, so fill() refuses the ask as not filled
        in: no entity chosen, an entity of another domain (values_of drops it), an entity Home Assistant does not have or
        calls unavailable, an attribute it lacks, a state unknown."""
        out = {}
        states = getattr(self.manager.ha, 'states', {}) or {}
        for read in fetch.get('reads') or ():
            entity = chosen.get(read['option'])
            state = states.get(entity) if isinstance(entity, str) and entity else None
            if not state or state.get('state') == 'unavailable':
                continue
            if read['attribute'] == 'state':
                value = None if state.get('state') in (None, '', 'unknown') else state.get('state')
            else:
                value = (state.get('attributes') or {}).get(read['attribute'])
            if value is not None:
                out[f'{read["option"]}.{read["attribute"]}'] = value
        return out

    @staticmethod
    def line_of(inbox, tile, fetch, chosen, pick=None):
        """One tile's line of asking a fetch whose URL reads a chosen entity's attributes (0.27, plugin_fetch.Fetcher.get):
        the screen, the tile's place, its fetch, its options and which entities they chose, and for a fetch with `each`
        the value. It stays the same while only the attributes change (a place that moves), and is another one when a
        person changes an option, so a new choice is asked at once. None for a fetch that reads no attribute: its URL
        changes only when a person changes something."""
        if not fetch.get('reads') or tile is None:
            return None
        return json.dumps([inbox, tile.get('slot'), tile.get('entity'), fetch['id'],
                           sorted(plugin_fetch.words_of(chosen).items(), key=lambda kv: kv[0]),
                           (pick or {}).get('value')], default=str)

    def zone(self):
        """Home Assistant's zone as the app knows it (None until it has said): the zone a time without an offset is
        read in when its field names none of its own (plugin_fetch.epoch_of), whatever zone the app's machine is in."""
        return getattr(self.manager.ha, 'time_zone', None)

    async def tile_data(self, entry, tile, chosen, ask=True, inbox=None, placed=None):
        """What the screen gets for one tile: the mapped answer of its fetch, with "stale" or "wait". A fetch with `each`
        (0.12) puts the answers of its values together; one that has none yet is left out, one that failed makes the
        list stale, and only when none has an answer does the tile wait. `placed`: the tile of the layout (its slot), for
        the line of a fetch that reads an entity's attributes (line_of)."""
        if not tile.get('data'):
            return None
        fetch = entry.fetch(tile['data'])
        secrets = self.secret_values(entry, inbox)
        asks = self.asks(fetch, chosen, self.entity_values(fetch, chosen))
        if not asks:
            return {'wait': 'not_filled'}
        answers, waits, stale = [], [], False
        for values, pick in asks:
            line = self.line_of(inbox, placed, fetch, chosen, pick)
            kwargs = {'line': line} if line else {}
            try:
                if ask:
                    _, cached = await self.fetcher.get(entry.id, entry.manifest, fetch, values, secrets, **kwargs)
                else:
                    cached = self.fetcher.peek(entry.id, fetch, values, secrets, **kwargs)
            except plugin_fetch.FetchRefused as error:
                waits.append('not_filled' if 'not filled' in str(error) else 'refused')
                continue
            if not cached or cached['data'] is None:
                waits.append('failed' if cached and cached['error'] else 'asking')
                continue
            stale = stale or cached['stale']
            answers.append((cached['data'], values, pick))
        if not answers:
            return {'wait': next(w for w in ('refused', 'not_filled', 'failed', 'asking') if w in waits)}
        try:
            if fetch.get('each'):
                data = plugin_fetch.apply_each(fetch['map'], answers, self.zone())
            else:
                data = plugin_fetch.apply_map(fetch['map'], *answers[0], zone=self.zone())
        except Exception as error:   # an answer of another shape than the map expects
            LOG.warning('plugin %s: the answer did not fit its map (%s)', entry.id, error)
            return {'wait': 'failed'}
        if stale or 'failed' in waits:
            data['stale'] = True
        return data   # whole: what goes to a screen is fitted where its room is known (shared, fitted_data)

    def state_part(self, spec, entity, budget=X_BUDGET, updated=False, named=True):
        """(entity, what the screen gets of it) for a tile that belongs to an entity, or one an entity option chose
        (plugin API 0.15): its state, its name, the attributes `spec` names and the `fields` it takes out of them,
        bounded as every tile's: a text at plugin_fetch.TEXT_BYTES (an address only through `fields`, `as: url`), and the lists together within `budget`, each shortened from the
        end to the same length only when they do not fit (96 prices of a quarter of an hour fit, twice). An attribute
        named ..._at, ..._time or ...date that holds a moment goes as seconds since 1970, so the screen says it in its
        words. `updated`: also when Home Assistant last heard from the entity, in seconds since 1970 (an entity option's,
        so a tile of several sources can say how old its values are). `named`: with the entity's name."""
        if not spec or not spec.get('domains') or not entity:
            return None, None
        if entity.split('.')[0] not in spec['domains']:
            return entity, {'wait': 'wrong_entity'}
        state = self.manager.ha.states.get(entity) or {}
        attrs = state.get('attributes') or {}
        bounded = {}
        for name in spec.get('attributes', ()):
            value = attrs.get(name)
            if name.endswith(('_at', '_time', 'date')) and isinstance(value, str):
                moment = plugin_fetch.epoch_of(value, self.zone())
                if moment is not None:
                    bounded[name] = moment
                    continue
            if isinstance(value, bool) or (isinstance(value, (int, float)) and math.isfinite(value)):
                bounded[name] = value
            elif isinstance(value, str):
                bounded[name] = core.short(value, plugin_fetch.TEXT_BYTES)
            elif isinstance(value, list):
                # Texts and numbers; a list of objects reaches the screen through `fields` (raw_today[*].value).
                bounded[name] = [core.short(v, plugin_fetch.TEXT_BYTES) if isinstance(v, str) else v for v in value[:1000]
                                 if isinstance(v, str) or (isinstance(v, (int, float)) and not isinstance(v, bool)
                                                           and math.isfinite(v))]
        texts = {name: attrs[name] for name in spec.get('texts', ()) if isinstance(attrs.get(name), str)}
        zone = self.zone()
        for name, field in (spec.get('fields') or {}).items():
            bounded[name] = plugin_fetch.field_value(attrs, field, zone)
        part = {'state': core.short(str(state.get('state', 'unavailable')), 160),
                'name': core.short(attrs.get('friendly_name') or entity, plugin_fetch.TEXT_BYTES), 'attributes': bounded}
        if not named:
            del part['name']
        moment = plugin_fetch.epoch_of(state.get('last_updated'), zone) if updated else None
        if moment is not None:
            part['updated'] = moment
        for items in LIST_STEPS:
            shaped = {**part, 'attributes': {name: value if not isinstance(value, list) or items is None else value[:items]
                                             for name, value in bounded.items()}}
            for name, value in texts.items():
                shaped['attributes'][name] = core.short(value, SENTENCE_BYTES if items is None else plugin_fetch.TEXT_BYTES)
            if json_size(shaped) <= budget:
                return entity, shaped
        return entity, {'wait': 'too_large'}

    def entity_part(self, kind, tile, budget=X_BUDGET):
        """The tile's own entity (its `plugin_entity`), as state_part has it."""
        entity = (tile.get('options') or {}).get('plugin_entity')
        return self.state_part(kind, entity, budget)

    @staticmethod
    def option_entities(kind, chosen):
        """The selected Home Assistant entities of a plugin tile's entity options (plugin API 0.15)."""
        if not kind:
            return ()
        return tuple(value for option in kind.get('options', ()) if option['kind'] == 'entity'
                     for value in (chosen.get(option['id']),) if isinstance(value, str) and value)

    async def tile_message(self, index, tile, ask=True, inbox=None, features=()):
        """The state message of a plugin tile (core.state_message's shape): no entity behind it, its options, its data.
        `inbox`: the screen it goes to, whose own plugin of that id answers. `features`: what that screen's hello says."""
        plugin, tile_id = core.plugin_tile(tile['entity'])
        entry = self.known(plugin, inbox)
        kind = entry.tile(tile_id) if entry else None
        options = tile.get('options') or {}
        wire = {key: deepcopy(options[key]) for key in ('size', 'background', 'tap') if key in options}
        # The one place that says a tile takes the page over: over the whole page, where its plugin and the screen can,
        # unless switched off (docs/PLUGINS.md "Takeover").
        if (kind and kind.get('takeover') and core.TAKEOVER_FEATURE in (features or ()) and options.get('size') == 'full'
                and options.get('takeover') is not False):
            wire['takeover'] = True
        icon = options.get('icon')
        if tile_icons.carried(icon):
            wire['icon'] = tile_icons.carried(icon)
        elif kind:
            wire['icon'] = glyph(kind['icon'])
        if options.get('button'):
            wire.update(button_tile.wire(options['button'], tile.get('slot', index)))
        chosen = self.values_of(entry, kind, options.get('plugin')) if kind else dict(options.get('plugin') or {})
        if chosen:
            wire['plugin'] = chosen
        bound = (options.get('plugin_entity') or '') if kind and kind['domains'] else ''
        if bound:
            wire['pe'] = bound
        # `x` gets what the message leaves of its 4 KB (the tile's options count, a name of at most 80 bytes), and its
        # parts share that room by one rule (shared): the tile's own entity, the entities its entity options chose
        # (0.15, under x.entities.<option id>, each with its own "too_large" where it does not fit) and its data.
        room = min(X_BUDGET, page_delivery.MAX_MESSAGE - ENVELOPE - 80 - json_size(
            {'v': 1, 'op': 'state', 'i': index, 'entity': tile['entity'], 'name': '', 'state': 'ok', 'a': {}, 'o': wire}))
        own = (options.get('plugin_entity') or '') if kind else ''
        entity, whole = self.state_part(kind, own) if kind else (None, None)
        if entity:
            wire['pe'] = entity
        data = await self.tile_data(entry, kind, chosen, ask, inbox, tile) if kind else None
        picked = [(option, chosen[option['id']]) for option in (kind.get('options', ()) if kind else ())
                  if option['kind'] == 'entity' and isinstance(chosen.get(option['id']), str) and chosen[option['id']]]
        # Each part with its place in x, and how it is fitted to a budget. When a chosen entity would lose a value or half a
        # sentence that way (a printer's two dozen sensors), all of them do without their names, and then without when they
        # were last heard. A long list is no reason: that gives way by itself.
        for extras in ({'updated': True}, {'updated': True, 'named': False}, {'named': False}):
            places = [(('own',), lambda budget: self.state_part(kind, own, budget)[1])] if whole is not None else []
            full = {option['id']: self.state_part(option, selected, 1 << 30, **extras)[1] for option, selected in picked}
            for option, selected in picked:
                if full[option['id']] is not None:
                    # As it lies in x.entities: its key and its comma count with it.
                    places.append((option['id'], lambda budget, option=option, selected=selected, extras=extras: {
                        option['id']: self.state_part(option, selected, budget - len(option['id']) - 4, **extras)[1]}))
            if data:
                places.append((('data',), lambda budget: fitted_data(data, budget)))
            # The braces of x, "entities":{} and a comma between the parts are no part's own.
            fitted = dict(zip((place for place, _ in places),
                              shared(room - 16 - len(places), [shape for _, shape in places])))
            if not any(fitted[key][key] != part and not any(isinstance(value, list) for value in part['attributes'].values())
                       for key, part in full.items() if part and 'attributes' in part):
                break
        part, entities = fitted.get(('own',)), {}
        for option, _ in picked:
            entities.update(fitted.get(option['id']) or {})
        name = tile.get('name') or (part or {}).get('name') or (entry.text(kind['name']) if kind else tile_id)
        message = {'v': 1, 'op': 'state', 'i': index, 'entity': tile['entity'], 'name': core.words(name, 80),
                   'state': 'ok', 'a': {}, 'o': wire}
        if part or fitted.get(('data',)) or entities:
            message['x'] = {**(part or {}), **(fitted.get(('data',)) or {}), **({'entities': entities} if entities else {})}
            if json_size(message['x']) > room:   # the rule keeps this from happening; a screen never gets more
                LOG.error('plugin tile %s: its parts took more than their room', tile['entity'])
                message['x'] = {'wait': 'too_large'}
        return message

    async def choices(self, plugin, fetch_id, values, inbox=None, search=''):
        """The choices of an option with `options_from`, for the editor's inspector: [{value, label}]. `values`: the
        tile's other options as they are kept (0.12: typed, a list as a list); `search`: what the person typed in a
        searched list, the fetch's {search}, whose answer is soon forgotten."""
        entry = self.known(plugin, inbox)
        fetch = entry.fetch(fetch_id) if entry else None
        if not fetch or 'value' not in fetch['map']:
            raise ValueError(t('addon.errors.plugins.request'))
        clean = {}
        for key, value in plugin_fetch.words_of(values if isinstance(values, dict) else {}).items():
            if isinstance(key, str) and pm.ID.match(key) and key != pm.SEARCH:
                clean[key] = [v[:64] for v in value[:pm.MAX_MULTIPLE]] if isinstance(value, list) else value[:64]
        typed = (search if isinstance(search, str) else '').strip()[:pm.MAX_TEXT]
        if typed:
            clean[pm.SEARCH] = typed
        try:
            _, cached = await self.fetcher.get(entry.id, entry.manifest, fetch, clean, self.secret_values(entry, inbox),
                                               every=SEARCH_EVERY if typed else None)
        except plugin_fetch.FetchRefused:
            return {'choices': [], 'wait': 'not_filled'}
        if cached['data'] is None:
            return {'choices': [], 'wait': 'failed', 'error': cached['error']}
        return {'choices': plugin_fetch.apply_choices(fetch['map'], cached['data'], clean)}

    def plugin_tiles(self):
        """Every plugin tile on a screen's pages: [(inbox, tile)]."""
        out = []
        for inbox, layout in (getattr(self.manager, 'layouts', None) or {}).items():
            for tile in (layout or {}).get('tiles', []):
                if core.plugin_tile(tile.get('entity')):
                    out.append((inbox, tile))
        return out

    # ---- A plugin's screensaver (plugin API 0.14, docs/PLUGINS.md "A screensaver") ----
    def saver_kinds(self, inbox):
        """{key: (entry, saver)} of every screensaver of a plugin this screen runs: in this app's record of the screen
        (what it built in) and in the screen's hello (what its firmware has), `plugin:<plugin>.<saver>`."""
        sender = getattr(self.manager, 'page_senders', {}).get(inbox)
        out = {}
        for item in getattr(sender, 'plugins', None) or ():
            if not item.get('savers') or not self.store.get(inbox, item['id']):
                continue
            entry = self.known(item['id'], inbox)
            for saver_id in item['savers']:
                kind = entry.saver(saver_id) if entry else None
                if kind:
                    out[f'plugin:{entry.id}.{saver_id}'] = (entry, kind)
        return out

    def saver_plugins(self, screen, choice, states):
        """What screen_saver.message needs of a screen's plugins: {'faces': {key: step}, 'steps': {key: what the step
        draws from, None while it has nothing to show}, 'backdrops': the faces with the step's own picture under them}, or
        None for a screen without a plugin's screensaver."""
        inbox = screen.get('id')
        kinds = self.saver_kinds(inbox)
        if not kinds:
            return None
        steps = {}
        for key in choice.get('order') or ():
            if key in kinds and kinds[key][1]['step'] == 'own':
                setting = (choice.get('plugins') or {}).get(key) or {}
                steps[key] = self.saver_step(inbox, key, *kinds[key], setting, states)
        return {'faces': {key: kind['step'] for key, (_, kind) in kinds.items()}, 'steps': steps,
                'backdrops': {key for key, (_, kind) in kinds.items() if kind.get('backdrop')}}

    def saver_values(self, inbox, key, options):
        """A plugin saver's options with its manifest's defaults, as a tile's (values_of); as they are for one this screen
        does not have."""
        entry, kind = self.saver_kinds(inbox).get(key, (None, None))
        return self.values_of(entry, kind, options) if kind else dict(options or {})

    def saver_step(self, inbox, key, entry, kind, setting, states):
        """What a plugin's step of its own draws from (its fetch's answer and its entity, as a tile's `x`), or None
        while the step has nothing to show by its manifest's `when`."""
        options = self.values_of(entry, kind, setting.get('options'))
        room = min(X_BUDGET, page_delivery.MAX_MESSAGE - ENVELOPE - 160 - json_size(options))
        entity, part = self.entity_part(kind, {'options': {'plugin_entity': setting.get('entity', '')}}, room)
        if kind['domains'] and not entity:
            return None
        data = self.saver_cache.get((inbox, key)) if kind.get('data') else None
        when = kind.get('when', 'always')
        if when == 'data' and (not data or 'wait' in data):
            return None
        if isinstance(when, dict) and (states.get(entity) or {}).get('state') not in when['state']:
            return None
        # The step's entity and its data share the room by the tiles' rule (shared), less the room of `entity` below.
        setting_entity = setting.get('entity', '')
        shapers = ([lambda budget: self.state_part(kind, setting_entity, budget)[1]] if part is not None else []) + \
                  ([lambda budget: fitted_data(data, budget)] if data else [])
        parts = shared(room - 4 - len(shapers) - (json_size({'entity': entity}) if kind['domains'] else 0), shapers)
        if part is not None:
            part = parts.pop(0)
        step = {**(part or {}), **(parts.pop(0) if parts else {})}
        # The step's entity in its words (#286): the screen asks for the step's pictures `for` it, and the app shows
        # Home Assistant's own only for the entity chosen for the step. On a step of an entity it is always the app's,
        # so a field of the fetch's answer cannot stand in for it, and none while an entity of another domain waits.
        if kind['domains']:
            step.pop('entity', None)
            if 'wait' not in part:
                step['entity'] = entity
        return step

    def saver_steps(self):
        """Every plugin step of a screensaver with a fetch, on a screen whose screensaver is on: [(inbox, key, entry,
        saver, options)]."""
        out = []
        manager = self.manager
        for inbox in list(getattr(manager, 'layouts', None) or {}):
            screen = manager.screen(inbox) if hasattr(manager, 'screen') else None
            device = (screen or {}).get('device_id')
            choice = manager.savers.get(device) if device and hasattr(manager, 'savers') else None
            if not choice or not choice.get('show'):
                continue
            kinds = self.saver_kinds(inbox)
            for key in choice['order']:
                if key in kinds and key not in choice['off'] and kinds[key][1].get('data'):
                    entry, kind = kinds[key]
                    setting = (choice.get('plugins') or {}).get(key) or {}
                    out.append((inbox, key, entry, kind, self.values_of(entry, kind, setting.get('options'))))
        return out

    async def refresh_savers(self):
        """The fetches of the plugins' screensaver steps, as the tiles' (refresh_data): a pass when an answer changed."""
        changed = False
        seen = set()
        for inbox, key, entry, kind, options in self.saver_steps():
            seen.add((inbox, key))
            data = await self.tile_data(entry, kind, options, True, inbox)
            if self.saver_cache.get((inbox, key)) != data:
                self.saver_cache[(inbox, key)] = data
                changed = True
        for gone in set(self.saver_cache) - seen:
            del self.saver_cache[gone]
        if changed:
            self.manager.ha.changed.set()

    async def refresh_data(self):
        """One round of the fetch loop: ask what is due for every plugin tile on a screen, and send the tiles whose
        answer changed."""
        changed = set()
        for inbox, tile in self.plugin_tiles():
            plugin, tile_id = core.plugin_tile(tile['entity'])
            entry = self.known(plugin, inbox)
            kind = entry.tile(tile_id) if entry else None
            if not kind or not kind.get('data'):
                continue
            chosen = self.values_of(entry, kind, (tile.get('options') or {}).get('plugin'))
            fetch = entry.fetch(kind['data'])
            secrets = self.secret_values(entry, inbox)
            for values, pick in self.asks(fetch, chosen, self.entity_values(fetch, chosen)):
                line = self.line_of(inbox, tile, fetch, chosen, pick)
                kwargs = {'line': line} if line else {}
                try:
                    # Which question the tile is served and how often it changed: a line that moves on to its new
                    # question (0.27) is a change as much as a new answer is.
                    key, cached = self.fetcher.current(entry.id, fetch, values, secrets, **kwargs)
                    before = (key, (cached or {}).get('changed'))
                    key, cached = await self.fetcher.get(entry.id, entry.manifest, fetch, values, secrets, **kwargs)
                except plugin_fetch.FetchRefused:
                    continue
                if (key, cached['changed']) != before:
                    changed.add(tile['entity'])
        self.fetcher.forget_unused()
        # A screen or a plugin that is gone asks nothing more: its count of asks goes with its last minute.
        now = time.monotonic()
        for key in [k for k, asks in self.fetch_asks.items() if not any(now - at < 60 for at in asks)]:
            self.fetch_asks.pop(key, None)
        if changed:
            self.manager.ha.dirty.update(changed)
            self.manager.ha.changed.set()

    async def loop(self):
        while True:
            try:
                self.adopt_started()
                # The screensaver's steps first: the tiles' round forgets the answers nobody asked for in it.
                await self.refresh_savers()
                if self.plugin_tiles():
                    await self.refresh_data()
            except Exception as error:   # one plugin's trouble never stops the app
                LOG.warning('Plugin data round failed: %s', error)
            await asyncio.sleep(LOOP_SECONDS)
