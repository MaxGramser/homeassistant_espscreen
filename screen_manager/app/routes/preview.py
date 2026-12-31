"""The firmware's own drawing in the editor (docs/EMULATOR_ARCHITECTURE.md): what a screen would be sent, what a tap
asks, and pictures for a browser that draws nothing itself."""
import base64
import hashlib
import json
from collections import Counter
import logging

from aiohttp import web

import calendar_feed
import core
import drawn_text
import face_drawer
import header_bar
import page_delivery
import page_service
import preview_events
import preview_images
import preview_questions
import screen_saver
import text_tile
from core import entity_id, Grid, PREVIEW_CEILINGS, validate_header
from i18n import t
from page_layout import (bar_items, compile_tiles, FORMAT as PAGE_FORMAT, grid_of_record, refused_tiles, validate_document)
from routes.editor import Controller

LOG = logging.getLogger('screen_manager')


class Preview(Controller):
    def __init__(self, editor):
        super().__init__(editor)
        # The tiles drawn ahead (faces_ahead.py) are drawn as the ones asked for here.
        self.manager.ahead.draw, self.manager.ahead.versions = lambda data: self.drawn(data, cut=True), self.versions_on

    def routes(self):
        return [
            web.post('/api/calendar/preview', self.calendar),
            web.post('/api/text/preview', self.text),
            web.get('/api/text/entity', self.text_entity),
            web.post('/api/firmware-preview', self.view),
            web.post('/api/firmware-preview/ask', self.ask),
            web.post('/api/firmware-preview/draw', self.draw),
            web.post('/api/firmware-preview/tap', self.tap),
            web.post('/api/firmware-preview/saver', self.saver),
            web.post('/api/firmware-preview/image', self.image),
            web.get('/api/firmware-preview/events', self.events),
            web.get(r'/api/firmware-preview/images/{token:[A-Za-z0-9_-]{16,64}}.bmp', self.pixels),
            web.post('/api/header-preview', self.header),
        ]

    async def header(self, request):
        """The top bar as a screen would draw it right now, so the editor shows unsaved changes live."""
        data = await request.json()
        header = validate_header(data.get('header') if isinstance(data, dict) else None)
        return web.json_response({'items': header_bar.preview(header, self.manager.ha.states, self.manager.registry_index(),
                                                              getattr(self.manager.ha, 'units', {}), getattr(self.manager.ha, 'time_zone', None),
                                                              getattr(self.manager.ha, 'state_words', None))})

    async def calendar(self, request):
        """A calendar card as the screen would get it, for the editor (firmware 0.56.0): its events after the tile's
        filters, every place its calendars' events name, most used first, for the place filter's choices, and the
        calendars that take new events (Home Assistant's CREATE_EVENT), which "Status and booking" can book on."""
        data = await request.json()
        tile = data.get('tile') if isinstance(data, dict) else None
        if not isinstance(tile, dict) or not str(tile.get('entity', '')).startswith('calendar.'):
            raise ValueError(t('addon.errors.invalid_input'))
        try:
            options = calendar_feed.validate(tile.get('options') or {})
        except ValueError:
            options = {}
        tile = {'entity': tile['entity'], 'options': options}
        card = await self.manager.calendar_extras(tile)
        every = await self.manager.calendar_extras({'entity': tile['entity'], 'options': {k: v for k, v in options.items() if k in ('calendars', 'ahead')}})
        places = Counter(row[5] for row in every['e'] if row[5])
        bookable = [entity for entity, state in self.manager.ha.states.items() if entity.startswith('calendar.') and
                    isinstance(((state or {}).get('attributes') or {}).get('supported_features'), int) and
                    state['attributes']['supported_features'] & calendar_feed.CREATE_EVENT]
        return web.json_response({'cal': card, 'places': [place for place, _ in places.most_common(24)], 'bookable': sorted(bookable)})

    async def text(self, request):
        """A template tile as a screen would get it, for the editor's inspector (docs/TEXT_TILE.md): Home Assistant's
        rendering of the template once, its rows by the same text_tile.block the screens get, and the bytes they take
        of the screen's budget. The template runs with this app's token, as the tile's own subscription does."""
        data = await request.json()
        template = data.get('template') if isinstance(data, dict) else None
        try:
            template = text_tile.validate(template)
        except ValueError:
            raise ValueError(t('addon.errors.layout.text_template')) from None
        inbox = data.get('inbox') if isinstance(data.get('inbox'), str) else None
        budget = self.manager.text_caps(inbox)[0]
        if not self.manager.ha.online:
            raise ConnectionError(t('addon.errors.ha_unreachable'))
        result = await self.manager.templates.preview(template)
        block = result.block(budget)
        return web.json_response({'md': block, 'text': result.text, 'error': result.error, 'listeners': result.listeners,
                                  'bytes': text_tile.size(block), 'budget': budget})

    async def text_entity(self, request):
        """One entity as the template editor completes it: its state, its attributes and the states it may take
        (text_tile.entity_facts). The template itself reads any of them with the app's token, so the editor may too."""
        entity = request.query.get('entity', '')
        if not entity_id(entity):
            raise ValueError(t('addon.errors.invalid_input'))
        if entity not in self.manager.ha.states:
            raise web.HTTPNotFound()
        return web.json_response(text_tile.entity_facts(self.manager.ha.states[entity]))

    async def view(self, request):
        return web.json_response(await self.packets(await request.json()))

    async def packets(self, data):
        """The device's normal packets, for an unsaved layout. No device registration or HA actions."""
        grid = self.grid_asked(data)
        try:
            layout = validate_document(data.get('layout'), grid)
        except ValueError:
            refused = self.refused(data, grid)
            if not refused:
                raise
            return {'refused': refused}
        self.titles_as_on_glass(layout)
        record = {'format': PAGE_FORMAT, 'sourceGrid': {'columns': grid.columns, 'rows': grid.rows}, 'layout': layout}
        page = grid_of_record(record)
        tiles = compile_tiles(layout, page)
        # The map tiles of the page on the mockup are drawn from these (preview_images), as a screen's from its saved ones.
        self.manager.preview_tiles = tiles
        # A template tile of the preview is rendered now, not at the sync loop's next pass.
        if any(tile.get('entity') == text_tile.TEXT_TILE for tile in tiles):
            await self.manager.sync_templates()
        # The preview is this app's own firmware, built as the board's own tier is (web/wasm/toolchain.py TIERS): it is
        # sent what a screen of that board is sent, by the features such a preview draws (core.PreviewFeatures). It
        # draws an icon that stands in a text (drawn_text.py).
        board = data['shape'].get('board')
        features = core.PreviewFeatures(board if isinstance(board, str) else '')
        with drawn_text.drawing({}, True):
            values = [await self.manager.tile_message(index, tile, lamps=True, features=features, grid=page) for index, tile in enumerate(tiles)]
        shown = await self.show_examples(data.get('examples'), tiles, values, page, features)
        bars = self.bars(layout, features, data.get('bar_examples'))
        sections = core.sections_drawn(features)
        begin, initial_tiles, initial_bars, states = page_delivery.prepare(
            '', record, self.manager.page_region(), values, bars, (), sections,
            page_service.section_sums(self.manager, layout) if sections else None)
        revision = page_delivery.configuration(record, self.manager.page_region())
        own, follows = await self.plugin_values(data.get('plugins'), revision, record, tiles, shown)
        return {'revision': revision, 'follows': sorted(follows),
                'configuration': [begin, *initial_bars, *initial_tiles, {'op': 'commit'}],
                'values': [*own, *states, *[page_delivery.page_message(page, index, items, initial=False)
                                            for index, (page, items) in enumerate(zip(layout['pages'], bars))]]}

    @staticmethod
    def titles_as_on_glass(layout):
        """The titles somebody typed (the screen's, a page's, a section's) as a screen draws them (drawn_text.as_on_glass)."""
        layout['title'] = drawn_text.as_on_glass(layout['title'])
        for page in layout['pages']:
            title = page['topbar']['title']
            for named, key in [(title, 'text'), *((section, 'title') for section in page.get('sections') or [])]:
                if named.get(key):
                    named[key] = drawn_text.as_on_glass(named[key])

    @staticmethod
    def grid_asked(data):
        if not isinstance(data, dict) or not isinstance(data.get('shape'), dict):
            raise ValueError('A preview shape is required.')
        columns, rows = data['shape'].get('columns'), data['shape'].get('rows')
        if any(type(n) is not int or n < 1 or n > 8 for n in (columns, rows)) or columns * rows > 64:
            raise ValueError('Invalid preview grid.')
        return Grid(columns, rows, *PREVIEW_CEILINGS)

    @staticmethod
    def refused(data, grid):
        """`cards`: the layout is the editor's own cards, each asked for by itself (web/src/components/GlassFaces.vue).
        The ones no screen would take are named, and the editor asks again without them."""
        if data.get('cards') is not True:
            return {}
        try:
            return refused_tiles(data['layout'], grid)
        except (KeyError, TypeError, AttributeError):
            return {}

    async def show_examples(self, slots, tiles, values, grid, features):
        """`examples`: the slots whose tile is shown with its plugin's own example, where it has one, instead of what it
        reads now; returns the plugins that do. A tile that is on no page yet (the library's tiles of a plugin at each
        size) would only say that it waits to be set up (docs/EMULATOR_ARCHITECTURE.md, "The page editor's own cards")."""
        shown = set()
        if not isinstance(slots, list) or not core.plugins_enabled():
            return shown
        wanted = {slot for slot in slots if type(slot) is int}
        for index, tile in enumerate(tiles):
            plugin = core.plugin_tile(tile.get('entity'))
            if plugin and tile.get('slot') in wanted:
                span = 'x'.join(str(n) for n in grid.dimensions(core.tile_size(tile)))
                values[index] = await self.manager.plugins.example_message(index, tile, span, features=features) or values[index]
                shown.add(plugin[0])
        return shown

    def bars(self, layout, features, asked):
        """The top bar of each page. `bar_examples`: the plugins' items in it that this preview has no code for, so nothing
        would stand there. The editor's pages show the example of the plugin in its place (web/src/stores/topbar.ts
        stoodIn)."""
        examples = self.manager.plugins.bar_examples(asked) if isinstance(asked, list) and core.plugins_enabled() else None
        return [self.manager.header_message({'header': {'items': bar_items(page)}}, features, examples=examples)['items']
                for page in layout['pages']]

    async def plugin_values(self, asked, revision, record, tiles, shown):
        """(messages, what they follow) of the plugins whose own code this preview runs, and for which screen ({screen, abi,
        ids}). Their own entities get that screen's values (plugin_reads.py), their pictures follow what that screen's
        plugin may show, and the editor follows what those values come from. The layout is kept for what the preview asks
        next (preview_questions.py)."""
        runs = asked if core.plugins_enabled() and isinstance(asked, dict) else {}
        screen = str(runs.get('screen') or '')
        self.manager.keep_preview(revision, tiles, screen, record)
        if not isinstance(runs.get('ids'), list):
            return [], ()
        return await self.manager.plugins.preview_values(screen, runs['ids'], runs.get('abi'), shown)

    async def draw(self, request):
        """The same layout as pictures, drawn here for a browser that cannot (face_drawer.py): the question of
        firmware_preview with the glass beside it. Until Node is in (node_runtime.py) the answer says how far that is."""
        data = await request.json()
        if not isinstance(data, dict):
            raise ValueError('A preview shape is required.')
        if self.manager.node.path() is None:
            why = self.manager.node.want()
            return web.json_response({'state': 'unable', 'why': why} if why else {'state': 'preparing', 'percent': self.manager.node.percent()})
        try:
            return web.json_response(await self.drawn(data))
        except face_drawer.Unable as error:
            LOG.info('The app draws nothing: %s', error)
            return web.json_response({'state': 'unable', 'why': str(error)})

    async def drawn(self, data, cut=False):
        """The pages of a layout, or with `cut` its cards each as a picture of its own (faces_ahead.py); {'refused'} for
        tiles no layout takes, as preview_packets says it. Raises Unable when nothing can be drawn."""
        glass = face_drawer.glass_of(data.get('glass'))
        made = await self.packets(data)
        if 'refused' in made:
            return made
        count, only, offset = len(data['layout']['pages']), data.get('only'), data.get('offset')
        have = data.get('have') if isinstance(data.get('have'), list) else []
        settings = data.get('settings') if isinstance(data.get('settings'), dict) else {}
        runs = data.get('plugins') if core.plugins_enabled() and isinstance(data.get('plugins'), dict) else {}
        screen, plugins_run, modules = str(runs.get('screen') or ''), [], {}
        for plugin in runs.get('ids') if isinstance(runs.get('ids'), list) else []:
            body = await self.manager.plugins.module(plugin, runs.get('abi'), screen) if isinstance(plugin, str) else None
            if body:
                key = f'{plugin}@{hashlib.sha256(body).hexdigest()[:16]}'
                plugins_run.append({'id': plugin, 'key': key})
                modules[key] = base64.b64encode(body).decode()

        async def reply(asked):
            if asked.get('service') == 'esphome.screen_camera':
                shape = {name: glass[name] for name in ('width', 'height', 'dpi')} | ({'inks': glass['inks']} if glass['inks'] else {})
                return await preview_images.answer(self.manager, {'request': asked, 'shape': shape})
            said = asked.get('data') or {}
            return await self.plugin_answer({'screen': screen, 'plugin': said.get('plugin'), 'body': json.loads(said.get('body') or '{}'),
                                             'example': bool(data.get('examples'))})

        async def picture(url):
            status, body, _, _ = await self.manager.links.serve(url.rsplit('/', 1)[-1].partition('.')[0])
            return body if status == 200 else b''
        return await self.manager.drawer.draw(face_drawer.Question(
            said={'glass': glass, 'language': str(data.get('language') or 'en')[:16], 'bundle': made, 'plugins': plugins_run,
                  'settings': {'name': str(settings.get('name') or ''), 'values': settings.get('values') if isinstance(settings.get('values'), dict) else {}},
                  'offset': offset if type(offset) is int and abs(offset) <= 15 * 3600 else 0},
            have=[have[at] if at < len(have) and type(have[at]) is int else 0 for at in range(count)],
            only=only if type(only) is int and 0 <= only < count else -1, patient=data.get('patient') is True, cut=cut,
            reply=reply, picture=picture, modules=modules))

    async def versions_on(self, screen, abi):
        return {plugin['id']: plugin['version'] for plugin in await self.manager.plugins.modules_on(screen, abi)}

    async def ask(self, request):
        return web.json_response(await self.plugin_answer(await request.json()))

    async def plugin_answer(self, data):
        """A question of a plugin's code in the preview (tessera::send), answered as the screen's would be, by what only
        reads (Plugins.preview_reply)."""
        body = data.get('body') if isinstance(data, dict) else None
        reply = await self.manager.plugins.preview_reply(str(data.get('screen') or ''), data.get('plugin'), body, data.get('example') is True) \
            if core.plugins_enabled() and isinstance(body, dict) else None
        if reply is None:
            raise ValueError(t('addon.errors.plugins.request'))
        return {'op': 'plugin', 'p': data['plugin'], 'm': reply}

    async def saver(self, request):
        """The screensaver message of a choice that is being made (web/src/wasm/saver.ts): what the screen would be told."""
        data = await request.json()
        screen = self.manager.screen(str(data.get('screen', ''))) if isinstance(data, dict) else None
        if screen is None:
            raise ValueError(t('addon.errors.unknown_screen'))
        return web.json_response(self.manager.saver_message(screen, screen_saver.validate(data.get('screensaver'))))

    async def tap(self, request):
        """What a tap in the editor's Preview asks or does (preview_questions.py)."""
        return web.json_response(await preview_questions.answer(self.manager, await request.json()))

    async def image(self, request):
        return web.json_response(await preview_images.answer(self.manager, await request.json()))

    async def events(self, request):
        return await preview_events.stream(self.manager.ha.state_events, request)

    async def pixels(self, request):
        status, body, tag, kind = await self.manager.links.serve(request.match_info['token'])
        return web.Response(status=status, body=body, content_type=kind or 'image/bmp',
                            headers={'Cache-Control': 'no-store', **({'ETag': tag} if tag else {})})
