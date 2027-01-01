"""The cameras on tiles and full screen, and a screen's own camera (docs/CAMERA.md)."""
import asyncio
import logging
import os
import time

import camera_card
import core
import live_stream
import picture_legacy
import picture_links
import picture_question
import picture_service
import picture_sources
import preview_images
import screen_video
import talk_bridge

LOG = logging.getLogger('screen_manager')


class Cameras:
    def boot_cameras(self):
        # Pictures (docs/PICTURES.md): the cameras' snapshots and the players' covers, once for every screen; the links on
        # the camera port; the rules and the getting of every source; and the service that answers every question. And
        # the cameras of recent alerts (entity -> monotonic time) that a screen may open full screen without a tile.
        self.snapshots = picture_sources.Snapshots(lambda entity: self.camera_snapshot(entity),
                                                   fetch_cover=lambda entity: self.ha.media_image(self.followed(entity)),
                                                   picture=lambda entity: self.ha.media_picture(self.followed(entity)))
        # A camera live on a P4 (live_stream.py): its links and the sources behind them, on the camera port.
        # A screen's voice to a doorbell's speaker, through Home Assistant's two-way audio (talk_bridge, docs/DOORBELL.md).
        self.talks = talk_bridge.Links(lambda: self.ha.websocket(), sink=os.environ.get('SCREEN_TALK_SINK'))
        self.live = live_stream.LiveFeed(lambda entity: self.ha.camera_image(entity), lambda: self.ha.websocket(),
                                       lambda entity: self.ha.camera_streams(entity), live_tiles=self.live_tiles_of,
                                       screen_name=self.name_of)
        self.links = picture_links.Links()
        self.sources = picture_sources.Sources(picture_sources.Providers.of(self), self.snapshots)
        self.pictures = picture_service.Service(self, self.sources, self.links, self.live)

    def live_tiles_of(self, inbox):
        """How many live camera tiles the screen of `inbox` streams at once, from its hello (page_delivery.caps_of,
        firmware hw.h), or None while it is not connected or its firmware did not say."""
        sender = self.page_senders.get(self.aliases.get(inbox, inbox))
        if sender is None or getattr(sender, 'protocol', None) is None:
            return None
        return (getattr(sender, 'caps', None) or {}).get('live_tiles')

    def picture_turn_of(self, inbox):
        """How the screen of `inbox` takes its live pictures: turned as its glass is (90, 180 or 270, its hello's
        picture_turn), or 0 upright."""
        sender = self.page_senders.get(self.aliases.get(inbox, inbox))
        return (getattr(sender, 'caps', None) or {}).get('picture_turn') or 0 if sender is not None else 0

    def own_camera_of(self, inbox, screen, entity):
        """Whether `entity` is the screen of `inbox`'s own camera as Home Assistant shows it (Video in Home Assistant: the
        tessera_video camera on the screen's own device) and the screen draws a tile of it from the camera itself (its
        hello's own_camera, plugin API 0.22)."""
        sender = self.page_senders.get(self.aliases.get(inbox, inbox))
        if sender is None or not (getattr(sender, 'caps', None) or {}).get('own_camera'):
            return False
        item = self.registry_index().get(entity) or {}
        device = (screen or {}).get('device_id')
        if not device or item.get('platform') != screen_video.DOMAIN:
            return False
        if item.get('device_id') == device:
            return True
        # The camera on a device of its own beside the screen's, with the screen's MAC: Home Assistant kept the two
        # apart (seen on a reTerminal D1001, 2026-10-28), and it is the same screen.
        devices = {d.get('id'): d for d in getattr(self.ha, 'devices', None) or [] if isinstance(d, dict)}

        def macs(found):
            return {str(c[1]).lower() for c in (found or {}).get('connections') or []
                    if isinstance(c, (list, tuple)) and len(c) == 2 and c[0] == 'mac'}
        return bool(macs(devices.get(device)) & macs(devices.get(item.get('device_id'))))

    def live_camera(self, screen):
        """Whether this screen streams a camera live (live_stream.py): its hello while it is connected (`live`), else its
        board (a P4 that draws pictures). The editor offers Live for its camera tiles, as their default."""
        sender = self.page_senders.get(self.aliases.get(screen.get('id'), screen.get('id')))
        if sender is not None and getattr(sender, 'protocol', None) is not None:
            return live_stream.SCREEN_FEATURE in (getattr(sender, 'features', None) or ())
        shape = core.shape_of(screen) or {}
        return shape.get('chip') == 'ESP32-P4' and bool(shape.get('camera'))

    def camera_block(self, tile):
        """The `cc` block of a camera (camera_card.payload): what its device can be steered and switched with."""
        entity = tile['entity']
        return camera_card.payload(entity, self.ha.states, self.device_entries(entity), tile.get('options') or {},
                                   self.registry_index(), getattr(self.ha, 'state_words', None), self.device_name_of(entity))

    def camera_offer(self, entity):
        """What the editor offers for a camera's controls (camera_card.offer)."""
        return camera_card.offer(entity, self.device_entries(entity), self.ha.states, self.registry_index(),
                                 getattr(self.ha, 'state_words', None), self.device_name_of(entity))

    # ----- Camera images (firmware 0.2.57+) -----
    async def camera_loop(self):
        """Answer the cameras screens open full screen, a few at a time."""
        limit = asyncio.Semaphore(4)

        async def answer(request):
            async with limit:
                try:
                    await self.answer_camera(request)
                except Exception as error:
                    LOG.warning('Camera for %s was not sent (%s)', request.get('entity') if isinstance(request, dict) else '?', type(error).__name__)
        queue = getattr(self.ha, 'camera_requests', None)
        while queue is not None:
            request = await queue.get()
            asyncio.ensure_future(answer(request))

    def camera_allowed(self, inbox, entity):
        """A camera on the screen's own layout, or one a recent alert showed; for the editor's preview any entity Home
        Assistant has."""
        if preview_images.is_preview(inbox):
            return entity in self.ha.states
        seen = self.alert_cameras.get(entity)
        if seen is not None and time.monotonic() - seen < picture_links.STILL_SECONDS:
            return True
        if entity in self.saver_entities(inbox):
            return True
        tiles = self.layout_tiles(inbox)
        if entity in {tile['entity'] for tile in tiles}:
            return True
        return any(entity in self.plugin_cameras(tile, inbox) for tile in tiles)

    def plugin_cameras(self, tile, inbox):
        """The cameras somebody chose for a plugin's tile, in its options of kind entity that are for a camera: these its
        plugin may open full screen (plugin API 0.40, tessera::open_camera), whatever else it asks for."""
        if not core.plugin_tile(tile['entity']):
            return ()
        plugin, tile_id = core.plugin_tile(tile['entity'])
        entry = self.plugins.known(plugin, inbox)
        kind = entry.tile(tile_id) if entry else None
        if not kind:
            return ()
        chosen = self.plugins.values_of(entry, kind, (tile.get('options') or {}).get('plugin'))
        cameras = {'options': [option for option in kind['options'] if option['kind'] == 'entity' and 'camera' in option['domains']]}
        return tuple(value for value in self.plugins.option_entities(cameras, chosen) if value.startswith('camera.'))

    # ----- pictures (docs/PICTURES.md): every question a screen asks, answered by one service -----
    async def answer_camera(self, request):
        """One screen's question for a picture: the new shape (`q` with its number `n`, firmware with the feature
        `pictures`) or a shape of older firmware (picture_legacy), answered by the one service (picture_service)."""
        if not isinstance(request, dict):
            return
        inbox = self.aliases.get(request.get('inbox'), request.get('inbox'))
        screen = self.screen(inbox) if isinstance(inbox, str) else None
        if not screen or not screen.get('online') or not picture_question.draws_pictures(screen):
            return
        action = self.transport(inbox, screen)
        if not action:
            return
        if 'q' in request:
            try:
                number = int(request.get('n'))
            except (TypeError, ValueError):
                return
            shape = picture_question.shape_of(screen)
            question = picture_question.parse(request['q'], number, (shape.get('width', 0), shape.get('height', 0)))
            if question is None:
                LOG.info('A picture question from %s that cannot be read', screen['name'])
                return
            kind, entity = 'q', ''
        else:
            legacy = picture_legacy.read(request, screen, self.sources.index_of(inbox))
            if legacy is None:
                # A shape this app does not answer, or tiles that are not pictured tiles of the screen's layout.
                LOG.info('A picture request from %s that cannot be read: %s', screen['name'],
                         str(request.get('tiles') or request.get('entity') or '?')[:120])
                return
            question, kind, entity = legacy.question, legacy.kind, legacy.entity
        answer = await self.pictures.answer(inbox, screen, question)
        if answer is None:
            return  # on its way: the screen asks again (camera_view::ASK_AGAIN_MS)
        # An older screen's page of tiles reads which of them got a picture from the answer: '' where one got none.
        listing = ','.join(answer.shown) if kind == 'live' and len(question.places) > 1 and answer.url else entity
        message = picture_question.answer(question, answer.url, kind, listing, answer.meta or None)
        await self.send_auxiliary(inbox, message, action, request)
        what = ', '.join(source.text for source in dict.fromkeys(question.sources))
        LOG.info('Picture of %s on %s%s', what, screen['name'], ' (stream)' if answer.stream else '' if answer.url else ': none')
        if kind == 'saver' and not answer.url and question.sources[0].kind == 'cover':
            # The cover did not come: a pass right away, which gives the glass to the next step (cover_broken).
            self.ha.changed.set()

    async def camera_snapshot(self, entity):
        """A camera's picture of now: the newest frame of its stream while one runs for a screen (one source per camera
        for stills and streams, docs/PICTURES.md), else Home Assistant's snapshot."""
        frame = await self.live.latest(entity)
        return frame if frame is not None else await self.ha.camera_image(entity)
