"""What a tile and the top bar say: Home Assistant's state of an entity as one message to a screen, with what its card
needs beside it."""
import logging
import time

from aiohttp import ClientError

import header_bar
import light_effects
import scene_light
import template_service
import text_tile
from core import plugin_tile, state_message
from manager.tile_message import FORECAST_SECONDS, TileMessage

LOG = logging.getLogger('screen_manager')


class Tiles:
    def boot_tiles(self):
        self.forecasts = {}
        # The template tiles' results from Home Assistant (docs/TEXT_TILE.md).
        self.templates = template_service.TemplateService(self.ha)

    async def answer_options(self, request):
        """One screen's request: a light on its own layout, or a select on that light's device; a page it asked for."""
        if not isinstance(request, dict):
            return
        inbox = self.aliases.get(request.get('inbox'), request.get('inbox'))
        entity = request.get('entity')
        try:
            page = int(request.get('page') or 0)
        except (TypeError, ValueError):
            page = 0
        layout, screen = self.layout_of(inbox), self.screen(inbox) if isinstance(inbox, str) else None
        if not isinstance(entity, str) or not layout or not screen or not screen.get('online'):
            return
        names = light_effects.options_for(entity, self.ha.states, [tile['entity'] for tile in layout['tiles']], self.device_entries)
        action = self.transport(inbox, screen)
        if names is None or not action:
            return
        all_pages = light_effects.pages(names)
        await self.send_auxiliary(inbox, light_effects.message(entity, page, all_pages), action, request)

    # ----- The names a light's picker lists (app 0.2.83, firmware 0.2.70+) -----
    async def card_options_loop(self):
        """Answer a screen that opens a picker on a light's effects page: the effects of the light, or the options of a
        select on its device, one page per message."""
        while True:
            request = await self.ha.options_requests.get()
            try:
                await self.answer_options(request)
            except (ClientError, ConnectionError, TimeoutError, OSError, ValueError) as error:
                LOG.info('No options for %s (%s)', request.get('entity') if isinstance(request, dict) else '?', type(error).__name__)
            except Exception:   # one screen's request never ends the app
                LOG.exception('No options for %s', request.get('entity') if isinstance(request, dict) else '?')

    def summary_text(self, entity):
        """An entity's state as a section's band says it (docs/PAGES.md "Sections"): the top bar's words, number format
        and unit (header_bar.value); empty for a moment, which the band does not count down."""
        text, _ = header_bar.value(entity, self.ha.states.get(entity), self.registry_index().get(entity),
                                   getattr(self.ha, 'units', {}), getattr(self.ha, 'time_zone', None), getattr(self.ha, 'state_words', None))
        return text or ''

    def header_message(self, layout, features=None, cards=None, examples=None):
        """`features`: the screen's hello (page_delivery.Sender.features); None for this app's own firmware (the preview).
        `cards`: which tile's card each entity's item opens (core.bar_cards). `examples`: the plugins' items that show
        their example (header_bar.plugin_example)."""
        return header_bar.message(layout, self.ha.states, self.registry_index(), getattr(self.ha, 'units', {}), getattr(self.ha, 'time_zone', None),
                                  getattr(self.ha, 'state_words', None), features, cards, examples)

    def text_caps(self, inbox):
        """(bytes, tiles) of a screen's template tiles (text_tile.budget_of): what its hello's caps say, else the defaults."""
        sender = self.page_senders.get(inbox) if inbox else None
        return text_tile.budget_of(None, getattr(sender, 'caps', None))

    async def sync_templates(self):
        """Home Assistant renders the template of every template tile on a screen, and of the editor's last preview."""
        if not hasattr(self.ha, 'subscribe_template'):
            return
        wanted = set()
        for inbox, layout in self.layouts.items():
            wanted |= template_service.wanted_templates([layout.get('tiles', [])], self.text_caps(inbox)[1])
        wanted |= template_service.wanted_templates([self.preview_tiles])
        try:
            await self.templates.sync(wanted)
        except Exception as error:
            LOG.warning('Template tiles were not brought up to date (%s)', type(error).__name__)

    def text_message(self, index, tile, inbox=None):
        """A template tile's state message: its rows as Home Assistant last rendered them (`x.md`, text_tile.py), none
        while Home Assistant has not answered yet."""
        template = (tile.get('options') or {}).get(text_tile.OPTION)
        result = self.templates.result(template) if isinstance(template, str) else None
        block = result.block(self.text_caps(inbox)[0]) if result else None
        if not isinstance(template, str):
            block = text_tile.block('')
        return state_message(index, tile, self.ha.states, {'md': block} if block else None)

    async def tile_message(self, index, tile, lamps=False, features=None, inbox=None, grid=None):
        """The state message of one tile: state, options, extras, and the history the background task holds. `lamps`:
        the screen takes a light group's lamps (its hello said `group_lamps`, firmware 0.3.9+). `features`: the other
        flags its hello said (page_delivery), None where the screen's hello is not known. `inbox`: the screen it goes to.
        The editor's firmware preview says none: it is asked as core.PreviewFeatures of its board. `grid`: the page's,
        None on a route whose screens draw no tile that needs it."""
        # A plugin's tile (docs/PLUGINS.md): no entity behind it; its options and the data of its fetch, from the plugin of
        # that id this screen runs.
        if plugin_tile(tile['entity']):
            return await self.plugins.tile_message(index, tile, inbox=inbox, features=features)
        if tile['entity'] == text_tile.TEXT_TILE:
            return self.text_message(index, tile, inbox)
        return await TileMessage(self, index, tile, lamps, features, inbox, grid).build()

    async def cached(self, store, key, ttl, fetch):
        """What `fetch` gives, kept for `ttl` seconds in `store`; nothing (kept as long) where it fails."""
        entry = store.get(key)
        if not entry or time.monotonic() - entry[0] > ttl:
            try:
                value = await fetch()
            except Exception:
                value = []
            entry = store[key] = (time.monotonic(), value)
        return entry[1]

    async def scene_light(self, entity):
        """What a scene's lamps shine in (scene_light.py), None where Home Assistant does not tell."""
        if not hasattr(self.ha, 'scene_config'):
            return None
        config = await self.cached(self.ha.scene_configs, entity, scene_light.SECONDS, lambda: self.ha.scene_config(entity))
        return scene_light.light(config)

    def scene_due(self, tile):
        """Whether what a scene does is to be read again: an answer that did not come is asked for again this way too."""
        if (tile.get('options') or {}).get('display') not in scene_light.DISPLAYS:
            return False
        entry = getattr(self.ha, 'scene_configs', {}).get(tile['entity'])
        return not entry or time.monotonic() - entry[0] > scene_light.SECONDS

    def forecast_due(self, entity):
        entry = self.forecasts.get(entity)
        hourly = self.forecasts.get((entity, 'hourly'))
        return not entry or not hourly or time.monotonic() - min(entry[0], hourly[0]) > FORECAST_SECONDS
