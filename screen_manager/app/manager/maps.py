"""A map card's drawing: its streets, who is on it, and their photos (map_card.py, docs/MAP.md)."""
import asyncio
import io
import logging
import time
from collections import OrderedDict
from datetime import datetime, timedelta, timezone

import i18n
import map_card
import map_tiles
import tile_icons
from core import state_word
from i18n import screen_t

LOG = logging.getLogger('screen_manager')


class Maps:
    def boot_maps(self):
        # The streets of the map cards (app 0.4.33): one tile source for every screen, through Home Assistant. And the
        # last maps drawn, by their mark, frame and look: a screen in dark mode and one in light mode each have their
        # own, and a page that loads again for its camera does not draw its map again.
        self.map_source = map_tiles.TileSource(lambda z, x, y: self.ha.map_tile(z, x, y))
        self.map_renders = OrderedDict()
        self.map_drawing = {}                # the drawings under way, by what map_renders keeps them by
        self.map_provisional = OrderedDict() # a drawing some streets were missing from, and when it was made
        self.map_pictures = OrderedDict()
        self.map_hits = {}

    async def map_meta(self, mark, width, height, focus):
        """What a map opened over the whole glass brings beside its picture: where its markers are, the one a finger
        picked, and that one's card. Pixels and words, never a place."""
        sheet = {'h': self.map_hits.get((mark, width, height), [])[:16], 'f': focus}
        if focus:
            sheet['c'] = await self.map_sheet(focus)
        return sheet

    async def map_sheet(self, entity):
        """The card of a person or tracker picked on a full map, as Home Assistant's own map shows a selected one
        (hui-map-overview.ts): its state since when, its battery where it reports one, and the changes of the last day
        newest first, each with its time. Rows as the effects page draws them (an icon, a name, a value at the right),
        with Home Assistant's own icon and word for each state, in the screens' language and clock."""
        state = self.ha.states.get(entity) or {}
        a = state.get('attributes') or {}
        entry = self.registry_index().get(entity)
        words = getattr(self.ha, 'state_words', None)
        tz = getattr(self.ha, 'time_zone', None) or timezone.utc
        word = lambda value: state_word(entity, value, a, entry, words) or str(value or '')
        clock = lambda moment: i18n.screen_clock(moment.hour, moment.minute)
        # Home Assistant's icon for a person or tracker in that state (a person at home, one away), else a marker.
        icon = lambda value: tile_icons.default_glyph(entity, value, a, entry) or tile_icons.GLYPHS['map-marker']
        now = datetime.now(timezone.utc)
        since = ''
        try:
            moment = datetime.fromisoformat(str(state.get('last_changed', '')).replace('Z', '+00:00'))
            if now - moment < timedelta(hours=24):
                since = screen_t('addon.screen.map.since_time', time=clock(moment.astimezone(tz)))
        except (ValueError, TypeError):
            pass
        rows = [[icon(state.get('state')), word(state.get('state'))[:40], since[:24]]]
        battery = a.get('battery_level', a.get('battery'))
        if isinstance(battery, (int, float)) and not isinstance(battery, bool):
            level = max(10, min(100, round(battery / 10) * 10))
            glyph = tile_icons.GLYPHS.get('battery' if level == 100 else f'battery-{level}') or tile_icons.GLYPHS['battery']
            rows.append([glyph, screen_t('addon.screen.map.battery'), f'{round(battery)}{i18n.unit_suffix("%")}'])
        try:
            changes = await self.ha.state_changes(entity, 24)
        except Exception as error:
            LOG.info('No history for %s on the map (%s)', entity, type(error).__name__)
            changes = []
        activity, previous = [], None
        # The state the day began with is no change; a moment without a place (unavailable) is none either.
        for moment, value in changes:
            if value in ('unavailable', 'unknown', None):
                continue
            if previous is not None and value != previous:
                activity.append([icon(value), word(value)[:40], clock(datetime.fromtimestamp(moment, tz))])
            previous = value
        name = a.get('friendly_name') or entity.split('.', 1)[1]
        return {'t': str(name)[:60], 'r': (rows + activity[::-1])[:8]}

    # The maps kept drawn: a page's maps in both looks and the page before it.
    MAP_RENDERS_KEPT = 12

    # A map with streets missing is not kept, so the next look gets them; meanwhile an open full view asks every four
    # seconds, and on a slow host each drawing would take longer than that. It is drawn again after this long.
    MAP_PROVISIONAL_SECONDS = 60

    def map_render(self, tile, shape, dark, full=False, focus=None, move=None):
        """(mark, draw) of one saved map tile for CameraFeed.live: the mark is its movement mark and the look, `draw`
        reads Home Assistant's states and asks for the streets when it runs. A drawn card is kept by mark, frame and
        look, so two screens in different looks each keep their own, and one whose streets did not all come is not."""
        board = map_card.Board(shape)
        # The screen's look, unless the card keeps one of its own (`look`, app 0.4.36).
        dark = map_card.dark_for(tile, dark)
        look = 'd' if dark else 'l'

        def mark():
            # Without streets to be had it is another picture, so the one with streets replaces it when they come back.
            streets = '' if self.map_source.available() or not map_card.wants_streets(tile) else '-'
            moved = '@%d,%s,%s' % move if move else ''
            return f'{map_card.fingerprint(tile, self.ha.states, self.registry_index())}{look}{streets}{"f" if full else ""}{focus or ""}{moved}'

        async def draw(width, height):
            key = (mark(), width, height, board.scale, board.label)
            if key in self.map_renders:
                self.map_renders.move_to_end(key)
                self.map_hits[key[:3]] = self.map_renders[key].info.get('hits', [])
                return self.map_renders[key]
            held = self.map_provisional.get(key)
            if held and time.monotonic() - held[1] < self.MAP_PROVISIONAL_SECONDS:
                self.map_hits[key[:3]] = held[0].info.get('hits', [])
                return held[0]
            # A screen asks again after ten seconds, and a slow host may still be drawing: one drawing answers both.
            drawing = self.map_drawing.get(key)
            if drawing is None:
                drawing = self.map_drawing[key] = asyncio.ensure_future(drawn(key, width, height))
                drawing.add_done_callback(lambda _: self.map_drawing.pop(key, None))
            return await asyncio.shield(drawing)

        async def drawn(key, width, height):
            registry = self.registry_index()
            view = map_card.view_for(tile, self.ha.states, (width, height), board, registry, full, focus, move)
            wanted = view.tiles() if map_card.wants_streets(tile) else []
            streets = await self.map_source.tiles(wanted)
            photos = await self.map_photos(map_card.pictures_wanted(tile, self.ha.states, registry))
            image = await asyncio.get_running_loop().run_in_executor(
                None, lambda: map_card.render_tile(tile, self.ha.states, (width, height), board, dark, streets, registry, photos, full, focus, move))
            # Where its markers are, for a full view's finger (answer_map_full): kept as long as the picture is.
            self.map_hits[key[:3]] = image.info.get('hits', [])
            while len(self.map_hits) > self.MAP_RENDERS_KEPT:
                self.map_hits.pop(next(iter(self.map_hits)))
            if self.map_source.available() and len(streets) < len(wanted):
                image.info['provisional'] = True
                self.map_provisional[key] = (image, time.monotonic())
                while len(self.map_provisional) > self.MAP_RENDERS_KEPT:
                    self.map_provisional.popitem(last=False)
            else:
                self.map_renders[key] = image
                while len(self.map_renders) > self.MAP_RENDERS_KEPT:
                    self.map_renders.popitem(last=False)
            return image
        return mark, draw

    # The pictures of people kept for their markers, by address: a new picture is a new address.
    MAP_PHOTOS_KEPT = 32

    async def map_photos(self, wanted):
        """{entity: picture} for the markers that show one (app 0.4.36), fetched through Home Assistant as its own map
        does and kept by address. One that cannot be had leaves that marker with its initials."""
        from PIL import Image
        out = {}
        for entity, address in wanted.items():
            if address not in self.map_pictures:
                try:
                    raw = await self.ha.entity_picture(address)
                    picture = Image.open(io.BytesIO(raw))
                    picture.draft('RGB', (256, 256))
                    picture = picture.convert('RGB')
                    picture.thumbnail((256, 256))
                except Exception as error:
                    LOG.info('No picture for %s on the map (%s)', entity, type(error).__name__)
                    picture = None
                self.map_pictures[address] = picture
                while len(self.map_pictures) > self.MAP_PHOTOS_KEPT:
                    self.map_pictures.popitem(last=False)
            if self.map_pictures.get(address) is not None:
                out[entity] = self.map_pictures[address]
        return out
