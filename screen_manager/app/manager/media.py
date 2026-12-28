"""A player's library, its speakers, its colours and the covers it shows at rest (media_library.py, speakers.py,
rest_mosaic.py)."""
import asyncio
import logging
import time
from collections import OrderedDict

from aiohttp import ClientError, ClientTimeout

import media_library
import picture_sources
import rest_mosaic
import speakers
from core import media_extras
from home_assistant.answers import Refused

LOG = logging.getLogger('screen_manager')


class Media:
    def boot_media(self):
        # A media player's library (app 0.4.42, firmware 0.24.0, media_library.py): the widest features each player
        # reported (GitHub #88), the numbers each screen's items go by, the folders read a moment ago, the players
        # that browse, the colours of each cover, the item this app started last on each player, and the thumbnails.
        self.players = media_library.FeatureMemory(self.path.parent / 'media-features.json',
                                                   platform_of=getattr(self.ha, 'platform_of', None))
        self.ha.widen = self.players.widened
        self.shelves, self.folders, self.browsable, self.browse_probes = {}, OrderedDict(), {}, {}
        self.unbrowsable = set()  # players whose integration has no library (GitHub #505)
        self.grounds, self.ground_reads, self.started = OrderedDict(), {}, {}
        self.thumbnails = OrderedDict()
        # The covers a player at rest shows on its cover tile (rest_mosaic.py): its folder's covers (entity ->
        # (monotonic, [(thumbnail, title)])), the reads on their way, the players that showed them last and the turn.
        self.rest_pools, self.rest_reads, self.resting, self.rest_step = {}, {}, set(), None
        # Where a player plays (speakers.py): the speaker this app started each player's music on, which its card
        # follows, and the top of each player's library as far as it names accounts (entity -> (monotonic, ids)).
        self.outputs, self.accounts, self.account_probes = {}, {}, {}

    # ----- A media player's library (app 0.4.42, firmware 0.24.0+, media_library.py) -----
    def player_ground(self, entity, attrs):
        """The two colours of a player's cover ('RRGGBB,RRGGBB'), or None until they are read or when it has none. Read
        once per picture, from the same cover the screens load (picture_sources.Snapshots.cover); the screen gets them with the
        player's next state, so the card is whole before any picture comes."""
        mark = (media_extras(attrs) or {}).get('pic')
        if not mark:
            return None
        if mark in self.grounds:
            self.grounds.move_to_end(mark)
            return self.grounds[mark]
        if mark not in self.ground_reads:
            self.ground_reads[mark] = asyncio.ensure_future(self.read_ground(entity, mark))
        return None

    async def read_ground(self, entity, mark):
        colours = None
        try:
            raw = await self.snapshots.cover_raw(entity, picture_sources.FETCH_SECONDS)
            if raw:
                colours = await asyncio.get_running_loop().run_in_executor(None, media_library.ground_colours, raw)
        except Exception as error:
            LOG.info('No colours from the cover of %s (%s)', entity, type(error).__name__)
        finally:
            self.ground_reads.pop(mark, None)
        # '-': read, and nothing to speak of; the screen asks for the cover then without waiting any longer.
        self.grounds[mark] = colours or '-'
        while len(self.grounds) > 64:
            self.grounds.popitem(last=False)
        self.ha.dirty.add(entity)
        self.ha.changed.set()

    def player_browsable(self, entity, widest):
        """Whether a player's library opens. A player that says BROWSE_MEDIA does; Spotify at rest says nothing but
        answers the action all the same, so a player that does not say it is asked once (and again a while after a no).
        A player whose integration has no library at all (Home Assistant answers `unknown_error`: its NotImplementedError,
        which it logs as an error each time) is not asked again while the app runs (GitHub #505)."""
        if widest & media_library.BROWSE_MEDIA:
            return True
        if entity in self.unbrowsable:
            return False
        known = self.browsable.get(entity)
        if known and (known[1] or time.monotonic() - known[0] < media_library.BROWSABLE_SECONDS):
            return known[1]
        if entity not in self.browse_probes and getattr(self.ha, 'online', False):
            self.browse_probes[entity] = asyncio.ensure_future(self.probe_browse(entity))
        return bool(known and known[1])

    async def probe_browse(self, entity):
        found = False
        try:
            folder = await media_library.browse(self.ha.call_answer, entity)
            found = True
            self.folders[(entity, None)] = (time.monotonic(), folder)
        except Exception as error:
            LOG.info('The library of %s does not open (%s)', entity, type(error).__name__)
            if isinstance(error, Refused) and error.code == 'unknown_error':
                self.unbrowsable.add(entity)
        finally:
            self.browse_probes.pop(entity, None)
        self.browsable[entity] = (time.monotonic(), found)
        if found:
            self.ha.dirty.add(entity)
            self.ha.changed.set()

    # ----- The covers of a player at rest (rest_mosaic.py) -----
    def rest_pool(self, entity, widest):
        """The covers a player at rest shows, [] until its folder is read; read again after POOL_SECONDS."""
        known = self.rest_pools.get(entity)
        if (not known or time.monotonic() - known[0] >= rest_mosaic.POOL_SECONDS) and entity not in self.rest_reads \
                and getattr(self.ha, 'online', False) and self.player_browsable(entity, widest):
            self.rest_reads[entity] = asyncio.ensure_future(self.read_rest_pool(entity))
        return known[1] if known else []

    async def read_rest_pool(self, entity):
        pool = None
        try:
            top = await self.read_folder(entity, None)
            folder = rest_mosaic.folder_for(top)
            pool = rest_mosaic.pool_of(await self.read_folder(entity, folder) if folder else top)
            # The first covers fetched at once: a library whose pictures this app may not fetch (a server's own address
            # in the house) gives no mosaic, rather than a dark card of empty squares.
            first = await asyncio.gather(*(self.thumbnail(entity, thumb, title) for thumb, title in pool[:rest_mosaic.MIN_COVERS]))
            if sum(raw is not None for raw in first) <= rest_mosaic.MIN_COVERS // 2:
                pool = []
        except Exception as error:
            LOG.info('No covers at rest for %s (%s)', entity, type(error).__name__)
        finally:
            self.rest_reads.pop(entity, None)
        before = self.rest_pools.get(entity)
        # A read that failed keeps the covers there were, and is tried again after the same while.
        self.rest_pools[entity] = (time.monotonic(), pool if pool is not None else (before[1] if before else []))
        if pool is not None and (not before or before[1] != pool):
            LOG.info('Covers at rest for %s: %d', entity, len(pool))
            self.ha.dirty.add(entity)
            self.ha.changed.set()

    def rest_render(self, entity, rows=rest_mosaic.ROWS):
        """A player's mosaic for the page's strip (picture_sources, a cover tile's source): its mark now, and the covers of this
        turn drawn into the card's frame, `rows` of them along its shorter side (rest_mosaic.rows_for)."""
        pool = (self.rest_pools.get(entity) or (0, []))[1]

        async def draw(width, height):
            columns, lines, *_ = rest_mosaic.grid_of(width, height, rows)
            order = rest_mosaic.shown(len(pool), columns * lines, rest_mosaic.step_at(time.time()))
            raws = await asyncio.gather(*(self.thumbnail(entity, pool[n][0], pool[n][1]) for n in order))
            return await asyncio.get_running_loop().run_in_executor(None, rest_mosaic.draw, list(raws), width, height, rows)
        return (lambda: rest_mosaic.mark(pool, rest_mosaic.step_at(time.time())), draw)

    def rest_turn(self, dirty):
        """Every ROTATE_SECONDS the players that show covers at rest are drawn again: one cover moves on."""
        step = rest_mosaic.step_at(time.time())
        if step != self.rest_step:
            self.rest_step = step
            if dirty is not None:
                dirty |= self.resting
            self.resting = set()
        return dirty

    def account_holders(self, entity):
        """The players whose library lists this player's account (a Sonos lists a linked Spotify account), by name. A
        player's library top is read once and again after BROWSABLE_SECONDS; until then it holds nothing."""
        if self.platform_lookup(entity) not in speakers.SOURCE_SPEAKERS:
            return []
        entry = (self.registry_index().get(entity) or {}).get('config_entry_id')
        if not entry:
            return []
        now, found = time.monotonic(), []
        for other, state in list(self.ha.states.items()):
            if not isinstance(other, str) or not other.startswith('media_player.') or other == entity or not isinstance(state, dict):
                continue
            if state.get('state') in ('unavailable', 'unknown'):
                continue
            if not self.players.widest(other, state.get('attributes') or {}) & media_library.BROWSE_MEDIA:
                continue
            known = self.accounts.get(other)
            if (not known or now - known[0] >= media_library.BROWSABLE_SECONDS) and other not in self.account_probes \
                    and getattr(self.ha, 'online', False):
                self.account_probes[other] = asyncio.ensure_future(self.probe_account(other))
            if known and speakers.holds_account(known[1], entry):
                found.append(other)
        return sorted(found, key=lambda e: speakers.name_of(e, self.ha.states).lower())

    async def probe_account(self, entity):
        ids = ()
        try:
            folder = await self.read_folder(entity, None)
            ids = tuple(item['id'] for item in folder['items'])
        except Exception as error:
            LOG.info('The library of %s does not open (%s)', entity, type(error).__name__)
        finally:
            self.account_probes.pop(entity, None)
        before = self.accounts.get(entity)
        self.accounts[entity] = (time.monotonic(), ids)
        if not before or before[1] != ids:
            # The players whose menu lists this one show it now.
            self.ha.dirty.update(tile['entity'] for layout in self.layouts.values() for tile in layout['tiles']
                                 if tile['entity'].startswith('media_player.'))
            self.ha.changed.set()

    def speaker_menu(self, entity):
        """A player's speaker menu and inputs (speakers.menu); a player that plays itself again is followed no more."""
        output = self.outputs.get(entity)
        found = speakers.menu(entity, self.ha.states, self.platform_lookup, self.account_holders(entity), output)
        if output and not found['target'] and (self.ha.states.get(entity) or {}).get('state') == 'playing':
            self.outputs.pop(entity, None)
        return found

    def followed(self, entity):
        """The player a card shows: the speaker it follows (speakers.target_of), or the player itself."""
        return speakers.target_of(entity, self.ha.states, self.outputs.get(entity)) or entity

    def following_states(self, entity, target):
        """The states with the player's own state replaced by the speaker it follows, under the player's name."""
        own, other = self.ha.states.get(entity) or {}, self.ha.states.get(target) or {}
        attrs = {**(other.get('attributes') or {})}
        name = (own.get('attributes') or {}).get('friendly_name')
        if name:
            attrs['friendly_name'] = name
        return {**self.ha.states, entity: {**other, 'entity_id': entity, 'attributes': attrs}}

    async def read_folder(self, entity, item):
        """A folder of a player, read again only after FOLDER_SECONDS: a screen asks for its pages one by one."""
        key = (entity, (item['type'], item['id']) if item else None)
        cached = self.folders.get(key)
        if cached and time.monotonic() - cached[0] < media_library.FOLDER_SECONDS:
            return cached[1]
        folder = await media_library.browse(self.ha.call_answer, entity, item)
        self.folders[key] = (time.monotonic(), folder)
        while len(self.folders) > 32:
            self.folders.popitem(last=False)
        self.browsable[entity] = (time.monotonic(), True)
        self.unbrowsable.discard(entity)
        return folder

    async def spotify_route(self, entity, top=None):
        """How a favourite of this player plays a Spotify link (app 0.4.84): '' for a Spotify account itself, the account's
        config entry for a player whose library lists one (a Sonos), None for a player that plays no Spotify link. `top`
        is the library's top when it was just read."""
        if self.platform_lookup(entity) in speakers.SOURCE_SPEAKERS:
            return ''
        if top is None:
            try:
                top = await self.read_folder(entity, None)
            except (ClientError, ConnectionError, TimeoutError, OSError, ValueError):
                return None
        return media_library.spotify_entry(top['items'])

    async def spotify_card(self, kind, spotify_id):
        """(title, picture) of a Spotify item from Spotify's public oEmbed, without signing in. Not an official API: a
        favourite works without it, with the word of its kind for a name and the icon of its kind."""
        url = f'https://open.spotify.com/{kind}/{spotify_id}'
        try:
            async with self.ha.session.get(media_library.OEMBED, params={'url': url}, allow_redirects=False,
                                           timeout=ClientTimeout(total=media_library.OEMBED_SECONDS)) as response:
                response.raise_for_status()
                raw = bytearray()
                async for chunk in response.content.iter_chunked(16384):
                    raw += chunk
                    if len(raw) > media_library.OEMBED_BYTES:
                        raise ValueError('answer too large')
        except Exception as error:
            LOG.info('Spotify did not describe %s %s (%s)', kind, spotify_id, type(error).__name__)
            return None, None
        title, thumb = media_library.oembed_card(bytes(raw))
        if thumb and not await self.ha._allow_media_url(thumb):
            thumb = None
        return title, thumb

    def player_request(self, request):
        """(inbox, screen, entity, action) of a library request from a screen with that player on its layout, or None."""
        if not isinstance(request, dict):
            return None
        inbox = self.aliases.get(request.get('inbox'), request.get('inbox'))
        entity = request.get('entity')
        layout, screen = self.layout_of(inbox), self.screen(inbox) if isinstance(inbox, str) else None
        if not isinstance(entity, str) or not entity.startswith('media_player.') or not layout or not screen or not screen.get('online'):
            return None
        if entity not in {tile['entity'] for tile in layout['tiles']}:
            return None
        action = self.transport(inbox, screen)
        return (inbox, screen, entity, action) if action else None

    async def media_loop(self):
        """Answer the folders screens open and play what they tap, a few at a time."""
        limit = asyncio.Semaphore(4)

        async def answer(kind, request):
            async with limit:
                try:
                    if kind == media_library.BROWSE_EVENT:
                        await self.answer_browse(request)
                    elif kind == speakers.SPEAKER_EVENT:
                        await self.answer_speaker(request)
                    else:
                        await self.answer_play(request)
                except Exception as error:
                    LOG.warning('The library of %s did not answer (%s)', request.get('entity') if isinstance(request, dict) else '?', type(error).__name__)
        while True:
            kind, request = await self.ha.media_requests.get()
            asyncio.ensure_future(answer(kind, request))

    def media_token(self, value):
        try:
            token = int(value)
        except (TypeError, ValueError):
            return None
        return token if 0 <= token < 1 << 31 else None

    async def answer_browse(self, request):
        """One page of a folder: the top of the library (folder 0) or a folder a screen got a number for before."""
        found = self.player_request(request)
        token, page = self.media_token(request.get('folder')), self.media_token(request.get('page')) or 0
        if not found or token is None:
            return
        inbox, screen, entity, action = found
        shelf = self.shelves.setdefault(inbox, media_library.Shelf())
        item = shelf.get(entity, token) if token else None
        failed, folder = False, {'title': '', 'items': []}
        if token and (item is None or not item['expand']):
            failed = True
        else:
            try:
                folder = await self.read_folder(entity, item)
            except (ClientError, ConnectionError, TimeoutError, OSError, ValueError) as error:
                LOG.info('The library of %s did not open (%s)', entity, type(error).__name__)
                failed = True
        attrs = self.ha.states.get(entity, {}).get('attributes') or {}
        started = self.started.get(entity) if media_library.holds_media(self.ha.states.get(entity)) else None
        items = media_library.entries(folder, shelf, entity, attrs, started)
        all_pages = media_library.pages(items)
        await self.send_auxiliary(inbox, media_library.message(entity, token, folder['title'], page, all_pages, len(items), failed),
                                  action, request)

    async def answer_play(self, request):
        """Play what a screen tapped, on the speaker it chose (or where the player plays now)."""
        found = self.player_request(request)
        if not found:
            return
        inbox, screen, entity, action = found
        source = request.get('source') if isinstance(request.get('source'), str) and request.get('source') else None
        # A favourite's tile (firmware 0.24.0) names itself by its index: what it plays and its speaker are the tile's.
        if request.get('tile') not in (None, ''):
            index = self.media_token(request.get('tile'))
            tiles = (self.layout_of(inbox) or {}).get('tiles', [])
            tile = tiles[index] if index is not None and index < len(tiles) else None
            options = (tile or {}).get('options') or {}
            if not tile or tile['entity'] != entity or options.get('display') != 'favorite':
                return
            item = media_library.favorite_item(options.get('play'))
            source = source or options.get('speaker')
            order = {'shuffle': options.get('shuffle'), 'repeat': options.get('repeat')}
        else:
            order = {}
            token = self.media_token(request.get('item'))
            item = self.shelves.get(inbox, media_library.Shelf()).get(entity, token) if token else None
        if item is None or not item['play']:
            return
        attrs = self.ha.states.get(entity, {}).get('attributes') or {}
        # The speaker by its row in the menu (speakers.py): a Spotify Connect device is a source of the player, a
        # speaker of its library plays the item itself, and without one it plays where the card says it does.
        menu = self.speaker_menu(entity)
        row = speakers.find(menu, source)
        where = entity
        if row is not None and row['source']:
            source = row['source']
        elif row is not None and row['entity']:
            where, source = row['entity'], None
        elif source is None and menu['target']:
            where = menu['target']
        elif source is not None and source not in (attrs.get('source_list') or []):
            LOG.info('%s on %s: no speaker %s', item['title'], entity, source)
            return
        outcome = await media_library.start(self.ha.states, self.ha.call_service, where, item, source, **order)
        if outcome == 'playing':
            if where != entity:
                self.outputs[entity] = where
            elif source is not None:
                self.outputs.pop(entity, None)
            self.started[entity] = (item['type'], item['id'])
            # Every favourite of this player says again whether it is the one that plays.
            self.ha.dirty.add(entity)
            self.ha.changed.set()
        LOG.info('%s on %s from %s: %s', item['title'], entity, screen['name'], outcome)

    async def answer_speaker(self, request):
        """A tap in a player's speaker menu (firmware with speakers.FEATURE): pick a speaker, join or leave the group, or
        set a speaker's volume, each through Home Assistant's own action (speakers.plan)."""
        found = self.player_request(request)
        if not found:
            return
        inbox, screen, entity, action = found
        op = request.get('op') if request.get('op') in ('pick', 'join', 'leave', 'volume') else None
        menu = self.speaker_menu(entity)
        row = speakers.find(menu, request.get('speaker'))
        steps, follow = speakers.plan(entity, menu, row, op, self.ha.states, self.media_token(request.get('volume')))
        for domain, service, data in steps:
            await self.ha.call_service(domain, service, data)
        if follow == '':
            self.outputs.pop(entity, None)
        elif follow:
            self.outputs[entity] = follow
        self.ha.dirty.add(entity)
        self.ha.changed.set()
        if steps or follow is not None:
            LOG.info('%s of %s from %s: %s', op, request.get('speaker'), entity, screen['name'])

    async def thumbnail(self, entity, url, title=''):
        """A picture of a player's library, fetched once and kept a while (the library's covers and the favourites'); None
        when it does not come, and the next ask tries again."""
        if url not in self.thumbnails:
            try:
                raw = await self.ha.browse_image(entity, url)
            except Exception as error:
                LOG.info('No picture for %s (%s)', title or entity, type(error).__name__)
                return None
            self.thumbnails[url] = raw
            while len(self.thumbnails) > 96:
                self.thumbnails.popitem(last=False)
        self.thumbnails.move_to_end(url)
        return self.thumbnails[url]
